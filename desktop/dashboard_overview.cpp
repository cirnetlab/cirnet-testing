#include "dashboard_overview.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>
#include <algorithm>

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
    if (plans.value("ownerAcceptance").isBool() && sources.repository.isEmpty())
        overview.ownerAccepted = plans.value("ownerAcceptance").toBool();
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
        const OverviewLink link{"Roadmap", id, {}};
        if (state == "in-progress") ++*overview.activePlans;
        if (state == "verified" && total > 0 && passed == total) ++*overview.verifiedPlans;
        overview.progress->passed += passed;
        overview.progress->total += total;
        auto parent = plan.value("parentId").toString();
        // A plan contributes once to each of its containing roadmap groups.
        QSet<QString> parents;
        while (groups.contains(parent) && !parents.contains(parent)) {
            parents.insert(parent);
            const auto group = groups.value(parent);
            if (group.value("kind") == "roadmap") {
                auto &totalProgress = groupTotals[parent];
                totalProgress.title = group.value("title").toString();
                totalProgress.passed += passed;
                totalProgress.total += total;
            }
            parent = group.value("parentId").toString();
        }
        if (state == "blocked") {
            const auto blockers = recent.value("blockers").toArray();
            const auto detail = blockers.isEmpty() ? recent.value("summary").toString() : blockers.first().toString();
            overview.issues.append({OverviewIssueKind::PlanBlocked, title, detail, link});
        } else if (plan.value("criteriaFailed").toInt() > 0) {
            overview.issues.append({OverviewIssueKind::CriteriaFailed, title, {}, link});
        } else if (state == "verified" && total > 0 && passed == total && !overview.ownerAccepted.value_or(false)) {
            overview.issues.append({OverviewIssueKind::EvidenceReview, title, {}, link});
        }
        if (!recent.isEmpty()) {
            updates.append({recent.value("recordedAt").toString(),
                            {title, recent.value("status").toString(state), recent.value("summary").toString(),
                             {"Progress", id, {}}, recent.value("currentPlanRevision").toBool(true)}});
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
    overview.testsPassed = count(summary, "currentTestsPassed");
    overview.testsFailed = count(summary, "currentTestFailures");
    overview.benchmarks = count(summary, "currentBenchmarksMeasured");
    overview.incomplete |= partial || !overview.testsPassed || !overview.testsFailed || !overview.benchmarks;
    if (partial) {
        if (overview.testsPassed == 0) overview.testsPassed.reset();
        if (overview.testsFailed == 0) overview.testsFailed.reset();
        if (overview.benchmarks == 0) overview.benchmarks.reset();
    }
    QSet<QString> workloads;
    const auto rows = summary.value("workingIssues").toArray();
    for (const auto &value : rows) {
        const auto row = value.toObject();
        const auto repository = row.value("repository").toString();
        const auto run = row.value("runId").toString();
        if (repository.isEmpty() || run.isEmpty()) continue;
        workloads.insert(workloadKey(repository, row, "checkId"));
        const auto kind = row.value("status") == "FAIL" ? OverviewIssueKind::VerificationFailed
                                                        : OverviewIssueKind::VerificationBlocked;
        const auto subject = row.value("checkId").toString();
        const auto reason = row.value("reason").toString();
        const auto context = QFileInfo(repository).fileName();
        overview.issues.append({kind, subject, reason.isEmpty() ? context : context + " · " + reason, {"Evidence", run, repository}});
    }
    overview.additionalIssues = qMax(0, summary.value("workingIssueCount").toInt() - int(rows.size()));
    const auto capabilities = sources.capabilities.value("result").toObject().value("capabilities").toArray();
    QSet<QString> reasons;
    for (const auto &value : capabilities) {
        const auto capability = value.toObject();
        if (capability.value("availability") != "BLOCKED" || capability.value("integration") != "native"
            || workloads.contains(workloadKey(sources.capabilityRepository, capability, "id"))) continue;
        const auto reason = capability.value("reason").toString();
        const auto id = capability.value("id").toString();
        const auto key = reason.isEmpty() ? id : reason;
        if (reasons.contains(key)) continue;
        reasons.insert(key);
        overview.issues.append({OverviewIssueKind::Prerequisite, capability.value("label").toString(id), reason,
            {capability.value("kind") == "software-benchmark" ? "Benchmark" : "Quality", id, sources.capabilityRepository}});
    }
    if (!partial) {
        QSet<QString> repos;
        for (const auto &value : summary.value("currentMissingBaselines").toArray()) {
            const auto baseline = value.toObject();
            const auto repo = baseline.value("repository").toString();
            if (repos.contains(repo)) continue;
            repos.insert(repo);
            overview.issues.append({OverviewIssueKind::Baseline, baseline.value("workload").toString(),
                QFileInfo(repo).fileName(), {"Evidence", baseline.value("runId").toString(), repo}});
        }
        overview.benchmarkNeedsBaseline = !repos.isEmpty();
    }
}

} // namespace

DevelopmentOverview projectDevelopmentOverview(const OverviewSources &sources)
{
    DevelopmentOverview overview;
    projectPlans(overview, sources);
    projectCheckpoints(overview, sources);
    projectVerification(overview, sources);
    std::stable_sort(overview.issues.begin(), overview.issues.end(), [](const auto &left, const auto &right) {
        return left.kind < right.kind;
    });
    return overview;
}
