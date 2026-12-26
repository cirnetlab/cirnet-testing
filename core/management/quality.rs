//! Stable quality interfaces shared by the CLI and owner-side adapters.

use crate::management::queries::Value;
use std::collections::BTreeMap;

struct Adapter {
    id: &'static str,
    capability: &'static str,
    format: &'static str,
}

const ADAPTERS: &[Adapter] = &[
    Adapter {
        id: "cargo-llvm-cov",
        capability: "coverage",
        format: "llvm-coverage-json",
    },
    Adapter {
        id: "cargo-test",
        capability: "testing",
        format: "libtest-summary",
    },
    Adapter {
        id: "clang-tidy",
        capability: "analysis",
        format: "clang-tidy-sarif",
    },
    Adapter {
        id: "clippy",
        capability: "analysis",
        format: "cargo-diagnostic-jsonl",
    },
    Adapter {
        id: "eslint",
        capability: "analysis",
        format: "eslint-json",
    },
    Adapter {
        id: "llvm-cov",
        capability: "coverage",
        format: "llvm-coverage-json",
    },
    Adapter {
        id: "node-test",
        capability: "testing",
        format: "node-test-tap",
    },
    Adapter {
        id: "playwright",
        capability: "testing",
        format: "playwright-json",
    },
    Adapter {
        id: "rustsec",
        capability: "dependency-security",
        format: "cargo-audit-json",
    },
    Adapter {
        id: "vitest",
        capability: "testing",
        format: "vitest-json",
    },
];

#[derive(Clone, Copy, PartialEq, Eq)]
enum Verdict {
    Pass,
    Fail,
    NotRun,
    Blocked,
}

impl Verdict {
    fn parse(value: &str) -> Result<Self, String> {
        match value {
            "PASS" => Ok(Self::Pass),
            "FAIL" => Ok(Self::Fail),
            "NOT_RUN" => Ok(Self::NotRun),
            "BLOCKED" => Ok(Self::Blocked),
            _ => Err("invalid original verification verdict".to_owned()),
        }
    }

    fn label(self) -> &'static str {
        match self {
            Self::Pass => "PASS",
            Self::Fail => "FAIL",
            Self::NotRun => "NOT_RUN",
            Self::Blocked => "BLOCKED",
        }
    }
}

fn obligation(
    id: &str,
    value: &str,
    applicability: &str,
    provenance: &str,
) -> Result<Verdict, String> {
    if id.is_empty()
        || id.len() > 64
        || !id
            .bytes()
            .all(|ch| ch.is_ascii_lowercase() || ch.is_ascii_digit() || ch == b'-')
    {
        return Err("invalid check ID in quality aggregation".to_owned());
    }
    let verdict = Verdict::parse(value)?;
    if !matches!(
        applicability,
        "applicable" | "stale" | "incompatible" | "incomplete" | "unavailable"
    ) || !matches!(
        provenance,
        "machine-observation" | "independent-review" | "record-consistent" | "none"
    ) {
        return Err("invalid applicability or evidence provenance".to_owned());
    }
    Ok(match (applicability, provenance) {
        ("applicable", "machine-observation" | "independent-review") => verdict,
        ("unavailable", _) if verdict == Verdict::NotRun => Verdict::NotRun,
        _ => Verdict::Blocked,
    })
}

fn aggregate(observations: &[&str]) -> Result<Value, String> {
    if observations.len() > 512 {
        return Err("quality aggregation exceeds the obligation limit".to_owned());
    }
    let mut results = BTreeMap::new();
    for observation in observations {
        let fields: Vec<_> = observation.split(':').collect();
        let [id, verdict, applicability, provenance] = fields.as_slice() else {
            return Err("expected check:verdict:applicability:provenance".to_owned());
        };
        let effective = obligation(id, verdict, applicability, provenance)?;
        if results.insert(*id, effective).is_some() {
            return Err(format!("duplicate quality check {id}"));
        }
    }
    let verdict = if results.values().any(|status| *status == Verdict::Fail) {
        Verdict::Fail
    } else if results.values().any(|status| *status == Verdict::Blocked) {
        Verdict::Blocked
    } else if results.is_empty() || results.values().any(|status| *status == Verdict::NotRun) {
        Verdict::NotRun
    } else {
        Verdict::Pass
    };
    Ok(Value::object([
        ("technicalVerdict", Value::text(verdict.label())),
        (
            "technicalChecksSatisfied",
            Value::Bool(verdict == Verdict::Pass),
        ),
        ("ownerAccepted", Value::Bool(false)),
        (
            "outstanding",
            Value::list(
                results
                    .into_iter()
                    .filter(|(_, status)| *status != Verdict::Pass)
                    .map(|(id, _)| Value::text(id)),
            ),
        ),
    ]))
}

/// CLI-facing adapter catalog or technical aggregation.
pub fn query(args: &[&str]) -> Result<Value, String> {
    let result = match args {
        ["tools"] => Value::list(ADAPTERS.iter().map(|adapter| {
            Value::object([
                ("id", Value::text(adapter.id)),
                ("capability", Value::text(adapter.capability)),
                ("format", Value::text(adapter.format)),
                ("integration", Value::text("adapter")),
            ])
        })),
        ["aggregate", rows @ ..] => aggregate(rows)?,
        _ => return Err("unknown quality query".to_owned()),
    };
    Ok(Value::object([
        ("schemaVersion", Value::Count(1)),
        ("authority", Value::text("quality-read-model")),
        ("result", result),
    ]))
}
