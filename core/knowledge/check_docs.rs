//! Standalone binary entry point for the offline bilingual documentation checker.
//!
//! The inline modules mirror `core/knowledge/mod.rs` and `core/shared/mod.rs` so the
//! independent verification runner can compile this file directly with `rustc`.

mod shared {
    #[path = "../../shared/sha256.rs"]
    pub mod sha256;
}

mod knowledge {
    #[path = "../architecture.rs"]
    pub mod architecture;
    #[path = "../changelog.rs"]
    pub mod changelog;
    #[path = "../checker.rs"]
    pub mod checker;
    #[path = "../context.rs"]
    pub mod context;
    #[path = "../document_hygiene.rs"]
    pub mod document_hygiene;
    #[path = "../markdown.rs"]
    pub mod markdown;
}

fn main() -> std::process::ExitCode {
    knowledge::checker::run_cli()
}
