//! Keep direct rustc verification and Cargo on the same module graph.

#[path = "mod.rs"]
mod knowledge;
#[path = "../shared/integrity/mod.rs"]
mod shared;

fn main() -> std::process::ExitCode {
    knowledge::checker::run_cli()
}
