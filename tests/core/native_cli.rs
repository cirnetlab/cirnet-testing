use std::{
    path::Path,
    process::{Command, Output},
};

const IMPORT: &str = "a0ba3a4d7ad0f8928ce0f7d34953fad27f1c1f98";

fn cli() -> Command {
    let mut command = Command::new(env!("CARGO_BIN_EXE_cirnet-task"));
    command.arg("--json");
    command
}

fn successful(output: Output) -> String {
    assert!(
        output.status.success(),
        "{}",
        String::from_utf8_lossy(&output.stderr)
    );
    String::from_utf8(output.stdout).unwrap()
}

fn committed(args: &[&str]) -> String {
    let repo = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
    successful(
        cli()
            .arg("--repo")
            .arg(repo)
            .args(["--rev", IMPORT])
            .args(args)
            .output()
            .unwrap(),
    )
}

#[test]
fn phase_two_import_has_stable_records_and_no_implicitly_approved_work() {
    let validated = committed(&["validate"]);
    assert!(validated.contains("\"recordCount\":27"));
    let live = committed(&["task", "NV-005"]);
    assert!(live.contains("\"status\":\"APPROVED\""));
    assert!(live.contains("unresolved"));
    let historical = committed(&["task", "NV-010"]);
    assert!(historical.contains("\"archived\":true"));
    assert!(historical.contains("\"accepted\":false"));
    assert!(committed(&["record", "DEC-008"]).contains("Explicit Context persistence gate"));
    assert!(committed(&["record", "ISSUE-001"]).contains("Remote inventory differs"));
    assert!(committed(&["next"]).contains("\"result\":null"));
    assert_eq!(committed(&["tasks"]), committed(&["tasks"]));
}

#[test]
fn committed_repository_binding_checks_local_origin_head_and_root() {
    let repo = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
    let git = |args: &[&str]| {
        successful(
            Command::new("git")
                .current_dir(&repo)
                .args(args)
                .output()
                .unwrap(),
        )
        .trim()
        .to_owned()
    };
    let revision = git(&["rev-parse", "HEAD"]);
    let origin = git(&["config", "--local", "--get", "remote.origin.url"]);
    let verify = cirnet_task_engine::snapshot::verify_binding;
    assert!(Path::new(&verify(&repo, &origin, &revision).unwrap()).is_absolute());
    assert!(verify(&repo, &origin, &"0".repeat(40)).is_err());
    assert!(verify(&repo, "https://example.invalid/unrelated", &revision).is_err());
    assert!(verify(&repo.join("management"), &origin, &revision).is_err());
}

#[test]
fn quality_native_contract_keeps_applicability_separate_from_original_verdict() {
    let tools = successful(cli().args(["quality", "tools"]).output().unwrap());
    assert!(tools.contains("\"schemaVersion\":1"));
    assert!(tools.contains("\"id\":\"rustsec\""));
    assert!(tools.contains("\"integration\":\"adapter\""));
    assert!(!tools.contains("\"id\":\"graphify\""));
    assert!(!tools.contains("\"id\":\"solidcraft\""));
    let observed = successful(
        cli()
            .args([
                "quality",
                "aggregate",
                "unit:PASS:applicable:machine-observation",
                "analysis:PASS:stale:machine-observation",
            ])
            .output()
            .unwrap(),
    );
    assert!(observed.contains("\"technicalVerdict\":\"BLOCKED\""));
    assert!(observed.contains("\"outstanding\":[\"analysis\"]"));
    assert!(observed.contains("\"ownerAccepted\":false"));
    let failed = cli()
        .args([
            "quality",
            "aggregate",
            "unit:PASS:applicable:claimed",
            "unit:PASS:applicable:claimed",
        ])
        .output()
        .unwrap();
    assert_eq!(failed.status.code(), Some(2));
}

#[test]
fn retired_fixture_commands_are_rejected() {
    for args in [
        &["fixture-init", "unused"][..],
        &["--fixture", "unused", "recover"][..],
    ] {
        let output = cli().args(args).output().unwrap();
        assert_eq!(output.status.code(), Some(2));
        assert!(output.stdout.is_empty());
    }
}
