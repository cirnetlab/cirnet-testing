#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <optional>

struct OverviewLink {
    QString route, record, repository;
    bool operator==(const OverviewLink &) const = default;
};

enum class OverviewIssueKind {
    PlanBlocked, VerificationFailed, CriteriaFailed, Prerequisite, VerificationBlocked,
    Baseline, CheckpointDiscovery, CheckpointReview, UnfinishedCheckpoint, EvidenceReview
};

struct OverviewIssue {
    OverviewIssueKind kind;
    QString subject, detail;
    OverviewLink link;
    int count = 1;
    bool operator==(const OverviewIssue &) const = default;
};

struct OverviewProgress {
    QString title;
    int passed = 0, total = 0;
    bool operator==(const OverviewProgress &) const = default;
};

struct OverviewUpdate {
    QString title, status, summary;
    OverviewLink link;
    bool currentPlanRevision = true;
    bool operator==(const OverviewUpdate &) const = default;
};

struct OverviewSources {
    QJsonObject plans, checkpoints, activity, capabilities;
    QString repository, workspace, capabilityRepository;
    bool verificationScopeComplete = false;
    QString repositoryIdentity;
};

struct DevelopmentOverview {
    std::optional<int> activePlans, verifiedPlans, checkpoints, testsPassed, testsFailed, benchmarks;
    std::optional<bool> ownerAccepted;
    std::optional<OverviewProgress> progress;
    QList<OverviewProgress> roadmaps;
    QList<OverviewIssue> issues;
    QList<OverviewUpdate> activity;
    int additionalIssues = 0;
    bool incomplete = false, checkpointsInScope = false, benchmarkNeedsBaseline = false;
    bool operator==(const DevelopmentOverview &) const = default;
};

// Project only the observations supplied for this scope. No reads or writes are performed here.
DevelopmentOverview projectDevelopmentOverview(const OverviewSources &sources);
