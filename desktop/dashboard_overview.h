#pragma once

#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <optional>

QString planningRepositoryKey(const QString &repository);

struct OverviewLink {
    QString route, record, repository, revision;
    bool operator==(const OverviewLink &) const = default;
};

enum class OverviewIssueKind {
    PlanBlocked, VerificationFailed, CriteriaFailed, PerformanceRegression, Prerequisite, VerificationBlocked,
    CheckpointReview, UnfinishedCheckpoint, CriteriaStale, Baseline
};

struct OverviewIssue {
    OverviewIssueKind kind;
    QString subject, detail;
    OverviewLink link;
    int count = 1;
    QString verificationType, profile;
    double changePercent = 0;
    QList<QPair<QString, OverviewLink>> related;
    bool operator==(const OverviewIssue &) const = default;
};

struct OverviewProgress {
    QString title;
    int passed = 0, total = 0, failed = 0, stale = 0, unverified = 0;
    void add(const OverviewProgress &progress);
    bool operator==(const OverviewProgress &) const = default;
};

struct OverviewUpdate {
    QString title, status, summary;
    OverviewLink link;
    bool currentPlanRevision = true;
    QString recordedAt;
    bool currentlyVerified = false;
    bool operator==(const OverviewUpdate &) const = default;
};

enum class OverviewReadState { Unavailable, Loading, Refreshing, Stale, Incomplete, Empty, Ready, OutOfScope, NotConfigured };

struct OverviewObservation {
    OverviewReadState state = OverviewReadState::Unavailable;
    QString observedAt, reason, repository;
    bool operator==(const OverviewObservation &) const = default;
};

struct OverviewSources {
    QJsonObject plans, checkpoints, activity, capabilities;
    QString repository, workspace, capabilityRepository;
    bool verificationScopeComplete = false;
    QString repositoryIdentity;
    OverviewObservation planRead, checkpointRead, verificationRead, capabilityRead;
    QJsonObject acceptance;
    QJsonObject revisions;
    OverviewObservation acceptanceRead;
    bool multipleRepositories = false;
    QList<QJsonObject> scopedCapabilities;
    QList<OverviewObservation> capabilityBindings;
    std::optional<OverviewObservation> registryRead;
};

struct DevelopmentOverview {
    std::optional<int> activePlans, verifiedPlans, checkpoints, testsPassed, testsFailed, benchmarks;
    std::optional<int> testsBlocked, benchmarkFailures, benchmarkBlocked, benchmarkRegressions, benchmarkMissingBaselines, benchmarkSlower;
    OverviewLink testEvidence, benchmarkEvidence;
    std::optional<bool> ownerAccepted;
    OverviewLink acceptanceEvidence;
    std::optional<OverviewProgress> progress;
    QList<OverviewProgress> roadmaps;
    QList<OverviewIssue> issues;
    QList<OverviewUpdate> activity;
    int additionalIssues = 0;
    bool incomplete = false, checkpointsInScope = false, checkpointsLimitedScope = false, benchmarkNeedsBaseline = false;
    QString repository;
    OverviewObservation planRead, checkpointRead, verificationRead, capabilityRead, acceptanceRead;
    QList<OverviewObservation> capabilityBindings;
    std::optional<OverviewObservation> registryRead;
    bool operator==(const DevelopmentOverview &) const = default;
};

// Project only the observations supplied for this scope. No reads or writes are performed here.
DevelopmentOverview projectDevelopmentOverview(const OverviewSources &sources);
