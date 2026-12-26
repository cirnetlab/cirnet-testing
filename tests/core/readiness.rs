use cirnet_devkit::management::readiness::{assess, AssessError, Input, Readiness};

const PENDING: &str = include_str!("fixtures/prerequisite-in-review.md");
const ACCEPTED: &str = include_str!("fixtures/prerequisite-accepted.md");
const DEPENDENT: &str = include_str!("fixtures/dependent.md");

fn task(id: &str, status: &str, acceptance: &str, dependencies: &str, evidence: &str) -> String {
    format!(
        "# {id} — Synthetic task\n\n## 1. Metadata\n\n\
         - Task ID: {id}\n- Status: {status}\n- Owner acceptance: {acceptance}\n\
         - Depends on: {dependencies}\n- Repository: fixture\n- Milestone: trial\n\
         - Acceptance evidence: {evidence}\n\n## Acceptance Criteria\n\n- Synthetic only\n"
    )
}

#[test]
fn executed_but_unaccepted_work_blocks_until_accepted() {
    let before = assess(&[Input::operational(PENDING), Input::operational(DEPENDENT)]).unwrap();
    assert_eq!(before.rows()[0].id, "NV-901");
    assert_eq!(before.rows()[0].readiness, Readiness::Inactive);
    assert_eq!(before.rows()[1].readiness, Readiness::Blocked);
    assert_eq!(before.rows()[1].blocking_dependencies, ["NV-901"]);

    let after = assess(&[Input::historical(ACCEPTED), Input::operational(DEPENDENT)]).unwrap();
    assert_eq!(after.rows()[0].readiness, Readiness::Completed);
    assert_eq!(after.rows()[1].readiness, Readiness::Ready);
    assert!(after.rows()[1].blocking_dependencies.is_empty());
}

#[test]
fn orders_json_by_id_regardless_of_input_order() {
    let source_first =
        assess(&[Input::historical(ACCEPTED), Input::operational(DEPENDENT)]).unwrap();
    let consumer_first =
        assess(&[Input::operational(DEPENDENT), Input::historical(ACCEPTED)]).unwrap();
    assert_eq!(source_first.to_json(), consumer_first.to_json());
    assert!(source_first.to_json().contains("\"schemaVersion\":1"));
    assert_eq!(source_first.rows()[1].repository, "fixture-interface");
    assert_eq!(source_first.rows()[1].milestone, "foundation");
}

#[test]
fn approved_without_dependencies_is_ready_only_in_the_operational_store() {
    let approved = task("NV-903", "APPROVED", "PENDING", "none", "none");
    let assessment = assess(&[Input::operational(&approved)]).unwrap();
    assert_eq!(assessment.rows()[0].readiness, Readiness::Ready);
    assert!(matches!(
        assess(&[Input::historical(&approved)]),
        Err(AssessError::Metadata { .. })
    ));
}

#[test]
fn rejects_duplicate_id_across_active_and_archived_records() {
    assert_eq!(
        assess(&[Input::operational(PENDING), Input::historical(ACCEPTED)]).unwrap_err(),
        AssessError::DuplicateId("NV-901")
    );
}

#[test]
fn rejects_a_missing_historical_dependency_instead_of_considering_it_ready() {
    assert_eq!(
        assess(&[Input::operational(DEPENDENT)]).unwrap_err(),
        AssessError::MissingDependency {
            task: "NV-902",
            dependency: "NV-901",
        }
    );
}

#[test]
fn cancelled_history_is_resolved_but_does_not_satisfy_a_dependency() {
    let cancelled = task("NV-901", "CANCELLED", "PENDING", "none", "none");
    let assessment =
        assess(&[Input::historical(&cancelled), Input::operational(DEPENDENT)]).unwrap();
    assert_eq!(assessment.rows()[0].readiness, Readiness::Inactive);
    assert_eq!(assessment.rows()[1].readiness, Readiness::Blocked);
    assert_eq!(assessment.rows()[1].blocking_dependencies, ["NV-901"]);
}

#[test]
fn rejects_cycles_even_if_an_independent_task_would_be_ready() {
    let a = task("NV-901", "APPROVED", "PENDING", "NV-902", "none");
    let b = task("NV-902", "APPROVED", "PENDING", "NV-901", "none");
    let independent = task("NV-903", "APPROVED", "PENDING", "none", "none");
    let sources = [
        Input::operational(&a),
        Input::operational(&b),
        Input::operational(&independent),
    ];
    assert_eq!(assess(&sources).unwrap_err(), AssessError::Cycle);
}

#[test]
fn rejects_self_dependency() {
    let self_ref = task("NV-902", "APPROVED", "PENDING", "NV-902", "none");
    assert_eq!(
        assess(&[Input::operational(&self_ref)]).unwrap_err(),
        AssessError::SelfDependency("NV-902")
    );
}

#[test]
fn rejects_malformed_or_ambiguous_metadata() {
    let nested_dependency = task("NV-902", "APPROVED", "PENDING", "[NV-901]", "none");
    let duplicate_dependency = task("NV-902", "APPROVED", "PENDING", "NV-901, NV-901", "none");
    let duplicate_field = DEPENDENT.replace(
        "- Status: APPROVED",
        "- Status: APPROVED\n- Status: COMPLETED",
    );
    let mismatched_id = DEPENDENT.replace("Task ID: NV-902", "Task ID: NV-903");
    for invalid in [
        &nested_dependency,
        &duplicate_dependency,
        &duplicate_field,
        &mismatched_id,
    ] {
        assert!(
            matches!(
                assess(&[Input::operational(invalid)]),
                Err(AssessError::Metadata { .. })
            ),
            "unexpectedly valid metadata {invalid}"
        );
    }
}

#[test]
fn rejects_history_without_explicit_accepted_evidence() {
    let pending = task(
        "NV-901",
        "COMPLETED",
        "PENDING",
        "none",
        "verification/run.json",
    );
    let missing_ref = task("NV-901", "COMPLETED", "ACCEPTED", "none", "none");
    let escaping_ref = task("NV-901", "COMPLETED", "ACCEPTED", "none", "../proof.json");
    for invalid in [&pending, &missing_ref, &escaping_ref] {
        assert!(matches!(
            assess(&[Input::historical(invalid), Input::operational(DEPENDENT)]),
            Err(AssessError::Metadata { .. })
        ));
    }
}
