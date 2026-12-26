//! Exact local Git snapshots of the staged Context store.

mod process;

use crate::sha256;
use process::{Control, Failure};
use std::collections::BTreeMap;
use std::io::{BufRead, BufReader, Read, Write};
use std::path::Path;
use std::process::Command;
use std::sync::atomic::AtomicBool;
use std::time::Duration;

const CONTEXT_DIRECTORY: &str = "management/context";
const GIT_DEADLINE: Duration = Duration::from_secs(15);
const MAX_GIT_QUERY_BYTES: usize = 64 * 1024;
const MAX_TREE_BYTES: usize = 1024 * 1024;
const MAX_TREE_ENTRIES: usize = 4096;
const MAX_CONTEXT_PATH_BYTES: usize = 1024;
const MAX_CONTEXT_PATH_DEPTH: usize = 32;
const MAX_BATCH_HEADER_BYTES: u64 = 64;
const MAX_BLOB_BYTES: usize = 8 * 1024 * 1024;
const MAX_TOTAL_BLOB_BYTES: usize = 32 * 1024 * 1024;
// Import seal from Rules Phase 2 revision a0ba3a4d7ad0f8928ce0f7d34953fad27f1c1f98.
const MANIFEST_DIGEST: &str = "f90a61c9882930741c5948176ea977a6bf982e1f5d98fdb092911f58cc4ac334";
const LICENSE_DIGEST: &str = "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986";
// SHA-256 of sorted `destination sha256\n` entries for archive/ in the pinned migration manifest.
const ARCHIVE_DIGEST: &str = "834a444a93e6abf071f024b3710bd85ab286d0f1c570950ad0989b57746d4ccb";

#[derive(Debug)]
pub struct CommittedStore {
    pub revision: String,
    pub files: BTreeMap<String, Vec<u8>>,
}

/// Read the staged Context store from a full, locally available SHA-1 commit ID.
///
/// Rejects an invalid root or revision, non-regular storage entries, unreadable
/// objects, or changed sealed history. Reads raw object bytes independent of
/// worktree contents and disallows Git network transports. Git commands share
/// a 15-second deadline and the snapshot accepts up to 8 MiB per blob and 32 MiB total.
pub fn load(repo: &Path, revision: &str) -> Result<CommittedStore, String> {
    load_with_cancel(repo, revision, &AtomicBool::new(false))
}

/// Read a Git snapshot with a shared deadline and a caller-owned cancellation signal.
///
/// Setting `cancel` to true aborts at the next check and cleans up the Git process.
pub fn load_with_cancel(
    repo: &Path,
    revision: &str,
    cancel: &AtomicBool,
) -> Result<CommittedStore, String> {
    let control = Control::new(GIT_DEADLINE, cancel);
    control.check().map_err(|error| error.to_string())?;
    if !is_object_id(revision) {
        return Err("a full 40-digit Git commit ID is required".into());
    }
    let revision = revision.to_ascii_lowercase();
    let repo = worktree_root(repo, &control)?;
    let selector = format!("{revision}^{{commit}}");
    let resolved = git_output(
        &repo,
        &["rev-parse", "--verify", "--end-of-options", &selector],
        MAX_GIT_QUERY_BYTES,
        &control,
    )
    .map_err(|error| match error {
        Failure::Exit(_) => {
            format!("commit {revision} is unavailable in the selected local repository")
        }
        other => other.to_string(),
    })?;
    if resolved.strip_suffix(b"\n") != Some(revision.as_bytes()) {
        return Err(format!("{revision} is not an exact Git commit ID"));
    }

    let tree = git_output(
        &repo,
        &[
            "ls-tree",
            "-r",
            "-z",
            "--full-tree",
            &revision,
            "--",
            CONTEXT_DIRECTORY,
        ],
        MAX_TREE_BYTES,
        &control,
    )
    .map_err(|error| error.to_string())?;
    let files = read_blobs(&repo, tree_blobs(&tree)?, &control)?;
    verify_seals(&files)?;
    control.check().map_err(|error| error.to_string())?;
    Ok(CommittedStore { revision, files })
}

/// Verify a declared binding against the local worktree root, HEAD and local
/// origin configuration. Git never resolves or contacts the declared remote.
pub fn verify_binding(repo: &Path, origin: &str, revision: &str) -> Result<String, String> {
    verify_binding_with_cancel(repo, origin, revision, &AtomicBool::new(false))
}

/// Verify the local repository binding within a shared deadline and cancellation signal.
pub fn verify_binding_with_cancel(
    repo: &Path,
    origin: &str,
    revision: &str,
    cancel: &AtomicBool,
) -> Result<String, String> {
    let control = Control::new(GIT_DEADLINE, cancel);
    control.check().map_err(|error| error.to_string())?;
    if !origin.starts_with("https://") || !is_object_id(revision) {
        return Err("binding requires a committed HTTPS origin and full Git revision".to_owned());
    }
    let repo = worktree_root(repo, &control)?;
    let configured = git_output(
        &repo,
        &[
            "config",
            "--local",
            "--no-includes",
            "-z",
            "--get-all",
            "remote.origin.url",
        ],
        MAX_GIT_QUERY_BYTES,
        &control,
    )
    .map_err(|error| error.to_string())?;
    if configured.strip_suffix(b"\0") != Some(origin.as_bytes()) {
        return Err("local Git origin does not match the declared repository".to_owned());
    }
    let head = git_output(
        &repo,
        &["rev-parse", "--verify", "HEAD^{commit}"],
        MAX_GIT_QUERY_BYTES,
        &control,
    )
    .map_err(|error| error.to_string())?;
    if head.strip_suffix(b"\n") != Some(revision.as_bytes()) {
        return Err("local Git HEAD does not match the declared revision".to_owned());
    }
    repo.into_os_string()
        .into_string()
        .map_err(|_| "verified repository path is not UTF-8".to_owned())
}

fn worktree_root(repo: &Path, control: &Control<'_>) -> Result<std::path::PathBuf, String> {
    let repo = repo
        .canonicalize()
        .map_err(|error| format!("cannot resolve repository root: {error}"))?;
    let root = git_output(
        &repo,
        &["rev-parse", "--show-toplevel"],
        MAX_GIT_QUERY_BYTES,
        control,
    )
    .map_err(|error| error.to_string())?;
    let root = std::str::from_utf8(&root).map_err(|_| "Git repository path is not UTF-8")?;
    let root = root.trim_end_matches(['\r', '\n']);
    if Path::new(root).canonicalize().ok().as_ref() != Some(&repo) {
        return Err("the selected path must be a Git worktree root".into());
    }
    Ok(repo)
}

fn is_object_id(value: &str) -> bool {
    value.len() == 40 && value.bytes().all(|byte| byte.is_ascii_hexdigit())
}

fn git(repo: &Path) -> Command {
    let mut command = Command::new("git");
    command.current_dir(repo);
    for (name, _) in std::env::vars_os() {
        if name
            .to_string_lossy()
            .to_ascii_uppercase()
            .starts_with("GIT_")
        {
            command.env_remove(name);
        }
    }
    command
        .env("GIT_ALLOW_PROTOCOL", "")
        .env("GIT_NO_LAZY_FETCH", "1")
        .env("GIT_TERMINAL_PROMPT", "0")
        .args(["--no-replace-objects", "--no-optional-locks", "--no-pager"]);
    command
}

fn git_output(
    repo: &Path,
    arguments: &[&str],
    limit: usize,
    control: &Control<'_>,
) -> Result<Vec<u8>, Failure> {
    control.run(git(repo).args(arguments), false, move |_, stdout| {
        process::capture(stdout, limit)
    })
}

fn verify_seals(files: &BTreeMap<String, Vec<u8>>) -> Result<(), String> {
    for (path, expected) in [
        ("migration-manifest.json", MANIFEST_DIGEST),
        ("LICENSE", LICENSE_DIGEST),
    ] {
        let bytes = files
            .get(path)
            .ok_or_else(|| format!("sealed Context file missing: {path}"))?;
        if sha256::hex(bytes) != expected {
            return Err(format!("sealed Context digest differs: {path}"));
        }
    }

    let mut inventory = String::new();
    for (path, bytes) in files
        .iter()
        .filter(|(path, _)| path.starts_with("archive/"))
    {
        inventory.push_str(path);
        inventory.push(' ');
        inventory.push_str(&sha256::hex(bytes));
        inventory.push('\n');
    }
    if sha256::hex(inventory.as_bytes()) != ARCHIVE_DIGEST {
        return Err(
            "sealed Context archive inventory or content differs from the migration manifest"
                .into(),
        );
    }
    Ok(())
}

fn tree_blobs(encoded: &[u8]) -> Result<BTreeMap<String, String>, String> {
    let listing =
        std::str::from_utf8(encoded).map_err(|_| "Context tree contains a non-UTF-8 path")?;
    let listing = listing
        .strip_suffix('\0')
        .ok_or("missing or malformed Context tree")?;
    let mut paths = BTreeMap::new();
    let mut blobs = BTreeMap::new();
    for (index, entry) in listing.split('\0').enumerate() {
        if index == MAX_TREE_ENTRIES {
            return Err("Git Context tree exceeds the entry limit".to_owned());
        }
        let (metadata, path) = entry
            .split_once('\t')
            .ok_or("malformed Context tree entry")?;
        let path = path
            .strip_prefix(CONTEXT_DIRECTORY)
            .and_then(|path| path.strip_prefix('/'))
            .ok_or("Git tree entry escaped the Context directory")?;
        if path.len() > MAX_CONTEXT_PATH_BYTES || path.split('/').count() > MAX_CONTEXT_PATH_DEPTH {
            return Err("Git Context tree path exceeds the size limit".to_owned());
        }
        let oid = metadata
            .strip_prefix("100644 blob ")
            .filter(|oid| is_object_id(oid))
            .ok_or_else(|| format!("Context entry is not a regular data file: {path:?}"))?;
        if path.split('/').any(|component| {
            component.is_empty()
                || component.starts_with('.')
                || component.ends_with('.')
                || !component
                    .bytes()
                    .all(|byte| byte.is_ascii_alphanumeric() || b"._-".contains(&byte))
        }) {
            return Err(format!("invalid Context path: {path:?}"));
        }
        for prefix in path
            .match_indices('/')
            .map(|(index, _)| &path[..index])
            .chain([path])
        {
            let entry = (prefix, prefix == path);
            if paths
                .insert(prefix.to_ascii_lowercase(), entry)
                .is_some_and(|prior| prior != entry)
            {
                return Err(format!("ambiguous Context path: {path:?}"));
            }
        }
        if blobs.insert(path.to_string(), oid.to_string()).is_some() {
            return Err(format!("duplicate Context path: {path:?}"));
        }
    }
    Ok(blobs)
}

fn read_blobs(
    repo: &Path,
    blobs: BTreeMap<String, String>,
    control: &Control<'_>,
) -> Result<BTreeMap<String, Vec<u8>>, String> {
    control
        .run(
            git(repo).args(["cat-file", "--batch"]),
            true,
            move |requests, stdout| {
                let requests =
                    requests.ok_or_else(|| "missing Git batch input stream".to_owned())?;
                batch_files(
                    requests,
                    &mut BufReader::new(stdout),
                    blobs,
                    MAX_TOTAL_BLOB_BYTES,
                )
                .map_err(Failure::from)
            },
        )
        .map_err(|error| error.to_string())
}

fn batch_files(
    mut requests: impl Write,
    responses: &mut impl BufRead,
    blobs: BTreeMap<String, String>,
    mut remaining: usize,
) -> Result<BTreeMap<String, Vec<u8>>, String> {
    let mut files = BTreeMap::new();
    for (path, oid) in blobs {
        writeln!(requests, "{oid}").map_err(|error| error.to_string())?;
        let bytes = read_blob(responses, &oid, remaining)
            .map_err(|error| format!("cannot read committed Context file {path}: {error}"))?;
        remaining -= bytes.len();
        files.insert(path, bytes);
    }
    // cat-file exits on request EOF. Any more response bytes belong to no request.
    drop(requests);
    if !responses
        .fill_buf()
        .map_err(|error| error.to_string())?
        .is_empty()
    {
        return Err("unexpected trailing Git batch output".into());
    }
    Ok(files)
}

fn read_blob(responses: &mut impl BufRead, oid: &str, remaining: usize) -> Result<Vec<u8>, String> {
    let mut line = Vec::new();
    responses
        .take(MAX_BATCH_HEADER_BYTES + 1)
        .read_until(b'\n', &mut line)
        .map_err(|error| error.to_string())?;
    if line.len() as u64 > MAX_BATCH_HEADER_BYTES {
        return Err("Git batch header exceeds the size limit".into());
    }
    let size = std::str::from_utf8(&line)
        .ok()
        .and_then(|line| line.strip_suffix('\n'))
        .and_then(|line| line.strip_prefix(oid))
        .and_then(|line| line.strip_prefix(" blob "))
        .filter(|length| {
            length.bytes().all(|byte| byte.is_ascii_digit())
                && (*length == "0" || !length.starts_with('0'))
        })
        .and_then(|length| length.parse().ok())
        .ok_or("missing blob or invalid Git batch response")?;
    if size > MAX_BLOB_BYTES || size > remaining {
        return Err("Git batch blob exceeds the individual or cumulative size limit".into());
    }
    let mut bytes = vec![0; size];
    let mut delimiter = [0];
    if responses.read_exact(&mut bytes).is_err()
        || responses.read_exact(&mut delimiter).is_err()
        || delimiter != *b"\n"
    {
        return Err("truncated blob or invalid Git batch delimiter".into());
    }
    Ok(bytes)
}

#[cfg(test)]
mod tests {
    use super::*;

    const PHASE_TWO: &str = "a0ba3a4d7ad0f8928ce0f7d34953fad27f1c1f98";

    fn repository() -> &'static Path {
        Path::new(env!("CARGO_MANIFEST_DIR"))
            .ancestors()
            .nth(2)
            .unwrap()
    }

    #[test]
    fn loads_exact_operational_and_archived_records_from_baseline() {
        let snapshot = load(repository(), PHASE_TWO).unwrap();

        assert_eq!(snapshot.revision, PHASE_TWO);
        assert_eq!(
            sha256::hex(&snapshot.files["tasks/nv-003.md"]),
            "156ffe7eecde536dce42e83886959af18eb715ed3a2a043b2100f6371db52a0c"
        );
        assert_eq!(
            sha256::hex(&snapshot.files["archive/tasks/nv-001.md"]),
            "60405f31141ee24f905065fd7912253903a4aa7e6c8796bf03c7dff6fedc0053"
        );
        assert_eq!(
            snapshot
                .files
                .keys()
                .filter(|path| path.starts_with("archive/"))
                .count(),
            22
        );
    }

    #[test]
    fn rejects_revision_selectors_and_full_noncommit_object_ids() {
        for revision in [
            "HEAD",
            "--all",
            "a0ba3a4",
            "f288702d2fa16d3cdf0035b15a9fcbc552cd88e7",
        ] {
            assert!(load(repository(), revision).is_err(), "accepted {revision}");
        }
    }

    #[test]
    fn seal_rejects_modified_archives_and_unapproved_inventory() {
        let snapshot = load(repository(), PHASE_TWO).unwrap();
        let mut files = snapshot.files;

        assert!(verify_seals(&files).is_ok());
        let original = files
            .insert(
                "archive/tasks/nv-001.md".into(),
                b"modified archive".to_vec(),
            )
            .unwrap();
        assert!(verify_seals(&files).unwrap_err().contains("archive"));
        files.insert("archive/tasks/nv-001.md".into(), original.clone());
        files.insert("archive/tasks/nv-999.md".into(), original);
        assert!(verify_seals(&files).unwrap_err().contains("archive"));
        files.remove("archive/tasks/nv-999.md");
        files.remove("archive/tasks/nv-001.md");
        assert!(verify_seals(&files).unwrap_err().contains("archive"));
    }

    #[test]
    fn rejects_symlinks_and_paths_that_escape_or_alias() {
        let oid = "f288702d2fa16d3cdf0035b15a9fcbc552cd88e7";
        for entry in [
            format!("120000 blob {oid}\tmanagement/context/link.md\0"),
            format!("100644 blob {oid}\tmanagement/context/../outside.md\0"),
            format!(
                "100644 blob {oid}\tmanagement/context/archive/one.md\0\
                     100644 blob {oid}\tmanagement/context/Archive/two.md\0"
            ),
            format!(
                "100644 blob {oid}\tmanagement/context/archive/one.md\0\
                     100644 blob {oid}\tmanagement/context/archive\0"
            ),
        ] {
            assert!(tree_blobs(entry.as_bytes()).is_err(), "accepted {entry:?}");
        }
    }

    #[test]
    fn git_batch_rejects_noncanonical_size_and_oversized_header() {
        let oid = "f288702d2fa16d3cdf0035b15a9fcbc552cd88e7";
        for size in ["+1".to_owned(), format!("{}1", "0".repeat(256))] {
            let response = format!("{oid} blob {size}\nx\n");
            assert!(read_blob(&mut response.as_bytes(), oid, MAX_TOTAL_BLOB_BYTES).is_err());
        }
    }

    #[test]
    fn git_batch_rejects_oversized_blob_before_reading_the_body() {
        let oid = "f288702d2fa16d3cdf0035b15a9fcbc552cd88e7";
        let response = format!("{oid} blob 33554432\n");
        let error = read_blob(&mut response.as_bytes(), oid, MAX_TOTAL_BLOB_BYTES).unwrap_err();
        assert!(error.contains("size limit"), "unexpected error: {error}");
    }

    #[test]
    fn git_batch_validates_identity_body_delimiter_and_eof() {
        let oid = "f288702d2fa16d3cdf0035b15a9fcbc552cd88e7";
        let blobs = BTreeMap::from([("one.md".to_owned(), oid.to_owned())]);
        for response in [
            format!("{oid} missing\n"),
            format!("{} blob 1\nx\n", "f".repeat(40)),
            format!("{oid} tree 1\nx\n"),
            format!("{oid} blob 2\nx"),
            format!("{oid} blob 1\nx!"),
            format!("{oid} blob 1\nx\nextra"),
        ] {
            assert!(batch_files(Vec::new(), &mut response.as_bytes(), blobs.clone(), 8).is_err());
        }
        let response = format!("{oid} blob 3\nx\0\n\n");
        let files = batch_files(Vec::new(), &mut response.as_bytes(), blobs, 3).unwrap();
        assert_eq!(files["one.md"], b"x\0\n");
    }

    #[test]
    fn git_batch_shares_a_cumulative_budget_across_blobs() {
        let oid = "f288702d2fa16d3cdf0035b15a9fcbc552cd88e7";
        let blobs = BTreeMap::from([
            ("one.md".to_owned(), oid.to_owned()),
            ("two.md".to_owned(), oid.to_owned()),
        ]);
        let response = format!("{oid} blob 2\nab\n{oid} blob 2\n");
        let error = batch_files(Vec::new(), &mut response.as_bytes(), blobs, 3).unwrap_err();
        assert!(error.contains("two.md") && error.contains("cumulative size limit"));
    }

    #[test]
    fn rejects_a_cancelled_snapshot_before_reading_git() {
        let cancel = AtomicBool::new(true);
        let error =
            load_with_cancel(Path::new("unused Git repository"), PHASE_TWO, &cancel).unwrap_err();
        assert_eq!(error, "Git snapshot read cancelled");
    }

    #[test]
    fn git_subprocess_times_out_with_an_owned_descendant_holding_the_pipe() {
        let cancel = AtomicBool::new(false);
        let control = Control::new(Duration::from_secs(2), &cancel);
        let result = control.run(&mut subprocess_fixture("descendant"), false, |_, stdout| {
            process::capture(stdout, 1024)
        });
        assert!(matches!(result, Err(Failure::TimedOut)), "{result:?}");
    }

    #[test]
    fn git_subprocess_rejects_a_live_descendant_even_after_output_eof() {
        let cancel = AtomicBool::new(false);
        let control = Control::new(Duration::from_secs(5), &cancel);
        let result = control.run(&mut subprocess_fixture("orphan"), false, |_, stdout| {
            process::capture(stdout, 1024)
        });
        assert!(matches!(result, Err(Failure::Containment(_))), "{result:?}");
    }

    #[test]
    fn git_subprocess_cancellation_releases_a_blocked_io_worker() {
        let cancel = AtomicBool::new(false);
        let control = Control::new(Duration::from_secs(10), &cancel);
        let (ready, observed) = std::sync::mpsc::sync_channel(1);
        std::thread::scope(|scope| {
            let cancel = &cancel;
            scope.spawn(move || {
                observed.recv_timeout(Duration::from_secs(5)).unwrap();
                cancel.store(true, std::sync::atomic::Ordering::Release);
            });
            let result = control.run(&mut subprocess_fixture("hold"), false, move |_, stdout| {
                let mut stdout = BufReader::new(stdout);
                let mut line = String::new();
                loop {
                    if stdout
                        .read_line(&mut line)
                        .map_err(|error| error.to_string())?
                        == 0
                    {
                        return Err("fixture exited before signalling readiness"
                            .to_owned()
                            .into());
                    }
                    if line.trim() == "snapshot fixture ready" {
                        ready.send(()).map_err(|error| error.to_string())?;
                        break;
                    }
                    line.clear();
                }
                process::capture(stdout, 1024)
            });
            assert!(matches!(result, Err(Failure::Cancelled)), "{result:?}");
        });
    }

    #[test]
    fn git_subprocess_discards_overflow_and_nonzero_exit() {
        let cancel = AtomicBool::new(false);
        let control = Control::new(Duration::from_secs(5), &cancel);
        let overflow = control.run(&mut subprocess_fixture("overflow"), false, |_, stdout| {
            process::capture(stdout, 1024)
        });
        assert!(
            matches!(overflow, Err(Failure::OutputLimit)),
            "{overflow:?}"
        );
        let failed = control.run(&mut subprocess_fixture("failure"), false, |_, stdout| {
            process::capture(stdout, 1024)
        });
        assert!(matches!(failed, Err(Failure::Exit(status)) if status.code() == Some(7)));
    }

    fn subprocess_fixture(scenario: &str) -> Command {
        let mut command = Command::new(std::env::current_exe().unwrap());
        command
            .args([
                "--exact",
                "snapshot::tests::git_subprocess_fixture",
                "--nocapture",
            ])
            .env("CIRNET_SNAPSHOT_TEST_SCENARIO", scenario);
        command
    }

    #[test]
    fn git_subprocess_fixture() {
        match std::env::var("CIRNET_SNAPSHOT_TEST_SCENARIO").as_deref() {
            Ok("hold") => {
                println!("snapshot fixture ready");
                std::io::stdout().flush().unwrap();
                std::thread::sleep(Duration::from_secs(30));
            }
            Ok("descendant") => {
                let child = subprocess_fixture("hold").spawn().unwrap();
                // Intentionally exit while a descendant still owns the stdout pipe.
                std::mem::drop(child);
                std::process::exit(0);
            }
            Ok("orphan") => {
                #[cfg(windows)]
                prevent_fixture_stdout_inheritance();
                let child = subprocess_fixture("hold")
                    .stdout(std::process::Stdio::null())
                    .spawn()
                    .unwrap();
                std::mem::drop(child);
                std::process::exit(0);
            }
            Ok("overflow") => {
                std::io::stdout().write_all(&[b'x'; 2048]).unwrap();
                std::io::stdout().flush().unwrap();
                std::thread::sleep(Duration::from_secs(30));
            }
            Ok("failure") => {
                println!("partial valid-looking output");
                std::process::exit(7);
            }
            Err(_) => {}
            Ok(other) => panic!("unknown Git subprocess fixture {other}"),
        }
    }

    #[cfg(windows)]
    fn prevent_fixture_stdout_inheritance() {
        use std::os::windows::io::{AsRawHandle, RawHandle};

        #[link(name = "kernel32")]
        unsafe extern "system" {
            fn SetHandleInformation(handle: RawHandle, mask: u32, flags: u32) -> i32;
        }

        // Redirecting a new child does not clear inheritance on this existing pipe.
        // SAFETY: The process keeps stdout open while only its inheritance bit changes.
        let changed = unsafe { SetHandleInformation(std::io::stdout().as_raw_handle(), 1, 0) };
        assert_ne!(changed, 0);
    }
}
