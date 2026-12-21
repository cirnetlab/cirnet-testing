#include "dashboard_overview.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>
#include <algorithm>

void OverviewProgress::add(const OverviewProgress &progress)
{
    passed += progress.passed;
    total += progress.total;
    failed += progress.failed;
    stale += progress.stale;
    unverified += progress.unverified;
}

namespace {

QJsonObject data(const QJsonObject &section)
{
    if (section.value("status") != "PASS") return {};
    return section.value("data").toObject();
}

bool sameRepository(const QString &left, const QString &right)
{
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    return QDir::cleanPath(left).compare(QDir::cleanPath(right), sensitivity) == 0;
}

bool matchesPlan(const QJsonObject &plan, const OverviewSources &sources)
{
    if (sources.repository.isEmpty()) return true;
    auto repository = plan.value("repository").toString();
    if (QDir::isAbsolutePath(repository)) return sameRepository(repository, sources.repository);
    if (repository.startsWith("https://github.com/", Qt::CaseInsensitive)) repository.remove(0, 19);
    if (repository.endsWith(".git")) repository.chop(4);
    const auto identity = sources.repositoryIdentity;
    if (repository.contains('/')) return !identity.isEmpty() && repository.compare(identity, Qt::CaseInsensitive) == 0;
    const auto slug = QFileInfo(identity.isEmpty() ? sources.repository : identity).fileName();
    return !repository.isEmpty() && repository.compare(slug, Qt::CaseInsensitive) == 0;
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
    auto path = QDir::cleanPath(repository);
#ifdef Q_OS_WIN
    path = path.toCaseFolded();
#endif
    return path + QChar::Null + row.value("kind").toString() + QChar::Null + row.value(field).toString();
}

void projectPlans(DevelopmentOverview &overview, const OverviewSources &sources)
{
    const auto plans = data(sources.plans);
    const auto metrics = plans.value("planMetrics");
    if (!metrics.isArray()) {
        overview.incomplete = true;
        if (sources.plans.value("status") == "BLOCKED")
            overview.issues.append({OverviewIssueKind::PlanBlocked, {}, sources.plans.value("reason").toString(), {"Roadmap", {}, {}}});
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
    for (const auto &value : metrics.toArray()) {
        const auto plan = value.toObject();
        if (!matchesPlan(plan, sources)) continue;
        const auto id = plan.value("id").toString();
        const auto title = plan.value("title").toString(id);
        const auto state = plan.value("state").toString();
        const int passed = plan.value("criteriaPassed").toInt();
        const int total = plan.value("criteriaTotal").toInt();
        const auto recent = plan.value("recent").toObject();
        const int failed = plan.value("criteriaFailed").toInt();
        const int stale = plan.value("criteriaStale").toInt();
        const OverviewProgress metrics{{}, passed, total, failed, stale, qMax(0, total - passed - failed - stale)};
        const OverviewLink link{"Roadmap", id, {}};
        if (state == "in-progress") ++*overview.activePlans;
        if (state == "verified" && total > 0 && passed == total) ++*overview.verifiedPlans;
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
        } else if (state == "verified" && total > 0 && passed == total) {
            overview.issues.append({OverviewIssueKind::EvidenceReview, title, {}, link});
        }
        if (!recent.isEmpty()) {
            updates.append({recent.value("recordedAt").toString(),
                            {title, recent.value("status").toString(state), recent.value("summary").toString(),
                             {"Progress", id, {}}, recent.value("currentPlanRevision").toBool(true),
                             recent.value("recordedAt").toString()}});
        }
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
    if (!overview.checkpointsInScope) return;
    const auto checks = data(sources.checkpoints);
    const auto discovery = checks.value("discovery").toObject();
    const auto candidates = discovery.value("Candidates");
    const auto blocked = discovery.value("Status") == "BLOCKED" || sources.checkpoints.value("status") == "BLOCKED";
    overview.incomplete |= !candidates.isArray() || blocked;
    if (blocked) {
        QStringList reasons;
        for (const auto &value : discovery.value("Blockers").toArray())
            if (!value.toString().isEmpty() && !reasons.contains(value.toString())) reasons.append(value.toString());
        overview.issues.append({OverviewIssueKind::CheckpointDiscovery, {},
            reasons.isEmpty() ? sources.checkpoints.value("reason").toString() : reasons.join(" · "), {"Continuity", {}, {}}});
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
    const bool partial = !sources.verificationScopeComplete || sources.activity.value("truncated").toBool()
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
    overview.benchmarkMissingBaselines = known("currentBenchmarkMissingBaselines");
    overview.benchmarkNeedsBaseline = overview.benchmarkMissingBaselines.value_or(0) > 0;

    const auto evidence = [&](const char *field) {
        const auto run = summary.value(field).toObject();
        if (overview.verificationRead.state == OverviewReadState::Stale || !run.value("runId").isString()) return OverviewLink{};
        return OverviewLink{"Evidence", run.value("runId").toString(), run.value("repository").toString()};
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
        if (issue.link.route != "Evidence" || !issue.profile.isEmpty()) continue;
        const QJsonObject workload{{"kind", issue.verificationType}, {"id", issue.subject}};
        workloads.insert(workloadKey(issue.link.repository, workload, "id"));
    }
    const auto capabilities = sources.capabilities.value("result").toObject().value("capabilities").toArray();
    QSet<QString> reasons;
    for (const auto &value : capabilities) {
        const auto capability = value.toObject();
        if (capability.value("availability") != "BLOCKED" || capability.value("integration") != "native"
            || workloads.contains(workloadKey(sources.capabilityRepository, capability, "id"))) continue;
        const auto reason = capability.value("reason").toString();
        const auto id = capability.value("id").toString();
        const auto type = capability.value("kind").toString();
        const auto key = type + QChar::Null + (reason.isEmpty() ? id : reason);
        if (reasons.contains(key)) continue;
        reasons.insert(key);
        overview.issues.append({OverviewIssueKind::Prerequisite, capability.value("label").toString(id), reason,
            {type == "software-benchmark" ? "Benchmark" : "Quality", id, sources.capabilityRepository}, 1, type});
    }
}

void projectAcceptance(DevelopmentOverview &overview, const OverviewSources &sources)
{
    // The working planning ledger has no owner decision. Use a matched committed evidence report only.
    const auto report = data(sources.acceptance);
    const auto repository = report.value("repository").toString();
    const auto acceptance = report.value("acceptance").toObject();
    if (!sources.repository.isEmpty() && sameRepository(repository, sources.repository)
        && (acceptance.value("ownerAccepted").toBool() || acceptance.value("readyForOwnerAcceptance").toBool())) {
        overview.ownerAccepted = acceptance.value("ownerAccepted").toBool();
        overview.acceptanceEvidence = {"CommittedEvidence", {}, repository};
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
    if (!overview.checkpointsInScope) overview.checkpointRead.state = OverviewReadState::OutOfScope;
    if (overview.checkpointRead.state == OverviewReadState::Ready && overview.checkpoints == 0)
        overview.checkpointRead.state = OverviewReadState::Empty;
    if (overview.planRead.state == OverviewReadState::Ready && overview.progress && overview.progress->total == 0)
        overview.planRead.state = OverviewReadState::Empty;
    for (const auto *source : {&overview.planRead, &overview.checkpointRead, &overview.verificationRead, &overview.capabilityRead}) {
        overview.incomplete |= source->state != OverviewReadState::Ready && source->state != OverviewReadState::Empty
            && source->state != OverviewReadState::OutOfScope;
    }
    std::stable_sort(overview.issues.begin(), overview.issues.end(), [](const auto &left, const auto &right) {
        return left.kind < right.kind;
    });
    return overview;
}
