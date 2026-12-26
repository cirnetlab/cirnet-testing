use cirnet_devkit::management::planning::Catalog;
use cirnet_devkit::management::quality;
use cirnet_devkit::management::queries::{envelope, query, Value};
use cirnet_devkit::management::snapshot;
use std::{collections::BTreeMap, env, path::Path, process::ExitCode, sync::atomic::AtomicBool};

static SNAPSHOT_CANCELLED: AtomicBool = AtomicBool::new(false);

#[cfg(unix)]
fn install_snapshot_cancellation() -> Result<(), String> {
    use std::{ffi::c_int, sync::atomic::Ordering};
    unsafe extern "C" {
        fn signal(number: c_int, handler: usize) -> usize;
    }
    extern "C" fn cancel(_number: c_int) {
        SNAPSHOT_CANCELLED.store(true, Ordering::Release);
    }
    // The async signal handler only sets an atomic flag. The snapshot
    // supervisor terminates and reaps the owned Git process group.
    for number in [2, 15] {
        if unsafe { signal(number, cancel as *const () as usize) } == usize::MAX {
            return Err("cannot install Git snapshot cancellation handler".to_owned());
        }
    }
    Ok(())
}

#[cfg(not(unix))]
fn install_snapshot_cancellation() -> Result<(), String> {
    // Windows Git subprocesses are in kill-on-close Jobs. Process exit
    // closes the owning handles even during console interruption.
    Ok(())
}

const USAGE: &str = "\
cirnet-task [--json] --repo PATH --rev FULL_COMMIT [--bind ID PATH]... COMMAND

cirnet-task [--json] quality tools | quality aggregate CHECK_RESULT...

Queries:
  project | bindings | roadmap | milestones | specs | plans | plan ID
  tasks [--state STATE] | task ID | record ID | ready | blocked | in-review
  explain ID | next | context ID | execution | validate";

fn main() -> ExitCode {
    let mut input: Vec<String> = env::args().skip(1).collect();
    let json = input.first().is_some_and(|arg| arg == "--json");
    if json {
        input.remove(0);
    }
    let args: Vec<_> = input.iter().map(String::as_str).collect();
    if matches!(args.as_slice(), [] | ["--help"] | ["-h"]) {
        println!("{USAGE}");
        return ExitCode::SUCCESS;
    }
    let result = match run(&args) {
        Ok(result) => result,
        Err(error) => {
            if json {
                let result = Value::object([
                    ("schemaVersion", Value::Count(1)),
                    ("error", Value::text(error)),
                ]);
                let mut output = String::new();
                result.json(&mut output);
                eprintln!("{output}");
            } else {
                eprintln!("cirnet-task: {error}");
            }
            return ExitCode::from(2);
        }
    };
    let mut output = String::new();
    if json {
        result.json(&mut output);
        println!("{output}");
    } else {
        result.human(&mut output, 0);
        print!("{output}");
    }
    ExitCode::SUCCESS
}

fn run(args: &[&str]) -> Result<Value, String> {
    match args {
        ["quality", command @ ..] => quality::query(command),
        ["--repo", root, "--rev", revision, command @ ..] => {
            install_snapshot_cancellation()?;
            let store = snapshot::load_with_cancel(Path::new(root), revision, &SNAPSHOT_CANCELLED)?;
            let catalog = Catalog::load(&store.revision, &store.files)?;
            let mut command = command;
            let mut bindings = BTreeMap::new();
            while let ["--bind", id, root, rest @ ..] = command {
                let record = catalog
                    .records
                    .get(*id)
                    .filter(|r| r.kind == cirnet_devkit::management::planning::Kind::Repository)
                    .ok_or_else(|| format!("unknown repository binding {id}"))?;
                let verified = snapshot::verify_binding_with_cancel(
                    Path::new(root),
                    record.fields["origin"],
                    record.fields["revision"],
                    &SNAPSHOT_CANCELLED,
                )?;
                if bindings.insert(*id, verified).is_some() {
                    return Err(format!("duplicate repository binding {id}"));
                }
                command = rest;
            }
            Ok(envelope(
                &store.revision,
                query(&catalog, &bindings, command)?,
            ))
        }
        _ => Err("specify an exact committed snapshot (see --help)".to_owned()),
    }
}
