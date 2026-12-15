use crate::planning::{Catalog, Kind, Record, TaskView};
use std::{collections::BTreeMap, fmt::Write as _};

pub enum Value {
    Null,
    Bool(bool),
    Count(usize),
    Text(String),
    Array(Vec<Value>),
    Object(Vec<(&'static str, Value)>),
}

impl Value {
    pub fn text(text: impl Into<String>) -> Self {
        Self::Text(text.into())
    }

    pub fn object<const N: usize>(fields: [(&'static str, Value); N]) -> Self {
        Self::Object(Vec::from(fields))
    }

    pub fn list(items: impl IntoIterator<Item = Value>) -> Self {
        Self::Array(items.into_iter().collect())
    }

    pub fn optional(text: Option<&str>) -> Self {
        text.map_or(Self::Null, Self::text)
    }

    pub fn json(&self, output: &mut String) {
        match self {
            Self::Null => output.push_str("null"),
            Self::Bool(true) => output.push_str("true"),
            Self::Bool(false) => output.push_str("false"),
            Self::Count(n) => write!(output, "{n}").unwrap(),
            Self::Text(value) => json_string(value, output),
            Self::Array(values) => {
                output.push('[');
                for (index, value) in values.iter().enumerate() {
                    if index > 0 {
                        output.push(',');
                    }
                    value.json(output);
                }
                output.push(']');
            }
            Self::Object(fields) => {
                output.push('{');
                for (index, (key, value)) in fields.iter().enumerate() {
                    if index > 0 {
                        output.push(',');
                    }
                    json_string(key, output);
                    output.push(':');
                    value.json(output);
                }
                output.push('}');
            }
        }
    }

    pub fn human(&self, output: &mut String, depth: usize) {
        let indent = "  ".repeat(depth);
        match self {
            Self::Null => writeln!(output, "{indent}none").unwrap(),
            Self::Bool(value) => writeln!(output, "{indent}{value}").unwrap(),
            Self::Count(value) => writeln!(output, "{indent}{value}").unwrap(),
            Self::Text(value) => {
                for line in value.lines() {
                    writeln!(output, "{indent}{line}").unwrap();
                }
            }
            Self::Array(items) => {
                if items.is_empty() {
                    writeln!(output, "{indent}none").unwrap();
                }
                for item in items {
                    writeln!(output, "{indent}-").unwrap();
                    item.human(output, depth + 1);
                }
            }
            Self::Object(fields) => {
                for (key, value) in fields {
                    write!(output, "{indent}{key}").unwrap();
                    match value {
                        Self::Text(value) if !value.contains('\n') => {
                            writeln!(output, "  {value}").unwrap()
                        }
                        _ => {
                            output.push('\n');
                            value.human(output, depth + 1);
                        }
                    }
                }
            }
        }
    }
}

fn json_string(value: &str, output: &mut String) {
    output.push('"');
    for character in value.chars() {
        match character {
            '"' => output.push_str("\\\""),
            '\\' => output.push_str("\\\\"),
            c if c <= '\u{1f}' => write!(output, "\\u{:04x}", u32::from(c)).unwrap(),
            c => output.push(c),
        }
    }
    output.push('"');
}

pub fn envelope(revision: &str, fixture: bool, result: Value) -> Value {
    Value::object([
        ("schemaVersion", Value::Count(1)),
        ("revision", Value::text(revision)),
        (
            "sourceRoot",
            Value::optional((!fixture).then_some("management/context")),
        ),
        (
            "authority",
            Value::text(if fixture {
                "synthetic-fixture-only"
            } else {
                "staged-read-only"
            }),
        ),
        ("result", result),
    ])
}

fn source(record: &Record<'_>) -> Value {
    Value::object([
        ("path", Value::text(record.path)),
        ("sha256", Value::text(&record.digest)),
    ])
}

fn summary(record: &Record<'_>) -> Value {
    Value::object([
        ("id", Value::text(&record.id)),
        ("kind", Value::text(record.kind.name())),
        ("title", Value::text(record.title)),
        ("status", Value::text(record.status)),
        ("archived", Value::Bool(record.archived)),
        ("source", source(record)),
        ("scopeApproval", Value::optional(record.approval.as_deref())),
        (
            "acceptanceReceipt",
            Value::optional(record.acceptance.as_deref()),
        ),
    ])
}

fn related(catalog: &Catalog<'_>, key: &str, id: &str, kind: Kind) -> Value {
    Value::list(
        catalog
            .records
            .values()
            .filter(|record| record.kind == kind && record.field(key) == Some(id))
            .map(summary),
    )
}

fn binding(record: &Record<'_>, verified: Option<&String>, fixture: bool) -> Value {
    Value::object([
        ("id", Value::text(&record.id)),
        ("origin", Value::optional(record.field("origin"))),
        ("revision", Value::optional(record.field("revision"))),
        ("binding", Value::optional(record.field("binding"))),
        ("localPath", Value::optional(verified.map(String::as_str))),
        (
            "verification",
            Value::text(if fixture {
                "synthetic-fixture"
            } else if verified.is_some() {
                "verified-local-origin-and-head"
            } else {
                "unresolved"
            }),
        ),
        ("source", source(record)),
    ])
}

fn task(record: &Record<'_>, view: &TaskView) -> Value {
    Value::object([
        ("id", Value::text(&record.id)),
        ("title", Value::text(record.title)),
        ("status", Value::text(record.status)),
        ("state", Value::text(view.state)),
        ("accepted", Value::Bool(view.accepted)),
        ("archived", Value::Bool(record.archived)),
        ("source", source(record)),
        (
            "executionSha256",
            Value::optional(record.execution_digest.as_deref()),
        ),
        ("scopeSha256", Value::text(&record.scope_digest)),
        ("milestone", Value::optional(view.milestone.as_deref())),
        ("plan", Value::optional(record.field("plan"))),
        ("priority", Value::optional(record.field("priority"))),
        (
            "repositories",
            Value::list(record.list("repositories").map(Value::text)),
        ),
        (
            "dependencies",
            Value::list(record.list("depends").map(Value::text)),
        ),
        (
            "blockers",
            Value::list(view.blockers.iter().map(Value::text)),
        ),
        ("scopeApproval", Value::optional(record.approval.as_deref())),
        (
            "acceptanceReceipt",
            Value::optional(record.acceptance.as_deref()),
        ),
    ])
}

fn execution_context(
    catalog: &Catalog<'_>,
    bindings: &BTreeMap<&str, String>,
    record: &Record<'_>,
    view: &TaskView,
) -> Value {
    let plan = record.field("plan").map(|id| &catalog.records[id]);
    let spec = plan
        .and_then(|plan| plan.field("spec"))
        .map(|id| &catalog.records[id]);
    let sections = [
        "Objective",
        "Requirements",
        "Approved decisions",
        "Scope & constraints",
        "Acceptance criteria",
        "Rules and Skills",
        "Results & evidence",
        "Stop conditions",
    ];
    let approved = view.state == "ready";
    Value::object([
        ("task", task(record, view)),
        ("scopeSha256", Value::text(&record.scope_digest)),
        (
            "canBeginFixtureWork",
            Value::Bool(approved && catalog.fixture),
        ),
        (
            "objective",
            Value::optional(record.sections.get("Objective").copied()),
        ),
        (
            "repositories",
            Value::list(
                record
                    .list("repositories")
                    .map(|id| binding(&catalog.records[id], bindings.get(id), catalog.fixture)),
            ),
        ),
        (
            "writableScope",
            Value::list(record.list("scope").map(Value::text)),
        ),
        (
            "plan",
            plan.map_or(Value::Null, |plan| {
                reference_sections(plan, &["Steps", "Scope", "Verification"])
            }),
        ),
        (
            "specification",
            spec.map_or(Value::Null, |spec| {
                reference_sections(
                    spec,
                    &[
                        "Requirements",
                        "Constraints",
                        "Exclusions",
                        "Technical references",
                    ],
                )
            }),
        ),
        ("taskSections", reference_sections(record, &sections)),
        (
            "continuity",
            Value::object([
                (
                    "action",
                    Value::text(if view.state == "continuity" {
                        "locate and bootstrap the existing Task Continuity checkpoint"
                    } else {
                        "check for an existing Task Continuity checkpoint before starting"
                    }),
                ),
                (
                    "recordSection",
                    Value::optional(
                        record
                            .sections
                            .get("Task Continuity")
                            .map(|_| "Task Continuity"),
                    ),
                ),
            ]),
        ),
        (
            "stopCondition",
            Value::text(if catalog.fixture {
                "Stop on a missing binding, authorization, dependency, or unexpected source revision. Fixture scope is synthetic."
            } else {
                "This historical snapshot carries no implementation or publication authority."
            }),
        ),
    ])
}

fn reference_sections(record: &Record<'_>, sections: &[&str]) -> Value {
    Value::object([
        ("record", summary(record)),
        (
            "sections",
            Value::list(
                sections
                    .iter()
                    .filter(|name| record.sections.contains_key(**name))
                    .map(|name| Value::text(*name)),
            ),
        ),
    ])
}

pub fn query(
    catalog: &Catalog<'_>,
    bindings: &BTreeMap<&str, String>,
    args: &[&str],
) -> Result<Value, String> {
    // Each Dashboard section is evaluated against the same validated catalog.
    let section = |name: &'static str| query(catalog, bindings, &[name]).map(|value| (name, value));
    match args {
        ["dashboard-overview"] => {
            return Ok(Value::object([
                section("validate")?,
                section("project")?,
                section("execution")?,
            ]));
        }
        ["dashboard-roadmap"] => {
            return Ok(Value::object([
                section("roadmap")?,
                section("milestones")?,
                section("specs")?,
                section("plans")?,
            ]));
        }
        _ => {}
    }
    let record = |id: &str| {
        catalog
            .records
            .get(id)
            .ok_or_else(|| format!("unknown record {id}"))
    };
    let task_row = |id: &str| {
        catalog
            .tasks
            .get(id)
            .ok_or_else(|| format!("unknown task {id}"))
    };
    let tasks = |state: Option<&str>| {
        Value::list(
            catalog
                .tasks
                .iter()
                .filter(move |(_, view)| state.is_none_or(|s| s == view.state))
                .map(|(id, view)| task(&catalog.records[id], view)),
        )
    };
    let records = &catalog.records;
    let views = &catalog.tasks;
    let typed = |kind: Kind| records.values().filter(move |record| record.kind == kind);
    let result = match args {
        ["validate"] => Value::object([
            ("status", Value::text("valid")),
            (
                "recordCount",
                Value::Count(
                    records
                        .values()
                        .filter(|r| r.kind != Kind::Reference)
                        .count(),
                ),
            ),
            ("taskCount", Value::Count(views.len())),
            (
                "readyCount",
                Value::Count(views.values().filter(|view| view.state == "ready").count()),
            ),
        ]),
        ["project"] => Value::object([
            ("records", Value::list(typed(Kind::Project).map(summary))),
            (
                "legacyReference",
                records.get("project-state.md").map_or(Value::Null, summary),
            ),
        ]),
        ["bindings"] => Value::object([
            (
                "repositories",
                Value::list(
                    typed(Kind::Repository)
                        .map(|r| binding(r, bindings.get(r.id.as_str()), catalog.fixture)),
                ),
            ),
            (
                "status",
                Value::text(if catalog.fixture {
                    "synthetic"
                } else {
                    "staged"
                }),
            ),
        ]),
        ["roadmap"] => Value::object([
            (
                "records",
                Value::list(typed(Kind::Roadmap).map(|r| {
                    let mut milestones: Vec<_> = typed(Kind::Milestone)
                        .filter(|m| m.field("roadmap") == Some(&r.id))
                        .collect();
                    milestones.sort_by_key(|m| {
                        m.fields["order"]
                            .parse::<u32>()
                            .expect("validated milestone order")
                    });
                    Value::object([
                        ("roadmap", summary(r)),
                        (
                            "milestones",
                            Value::list(milestones.into_iter().map(summary)),
                        ),
                    ])
                })),
            ),
            (
                "legacyReference",
                records.get("roadmap.md").map_or(Value::Null, summary),
            ),
        ]),
        ["milestones"] => Value::list(typed(Kind::Milestone).map(|r| {
            let ids = catalog
                .milestone_tasks
                .get(&r.id)
                .map(Vec::as_slice)
                .unwrap_or_default();
            let accepted = ids.iter().filter(|id| views[*id].accepted).count();
            Value::object([
                (
                    "milestone",
                    reference_sections(r, &["Objective", "Acceptance criteria"]),
                ),
                ("order", Value::optional(r.field("order"))),
                (
                    "dependencies",
                    Value::list(r.list("depends").map(Value::text)),
                ),
                ("tasks", Value::list(ids.iter().map(Value::text))),
                ("acceptedCount", Value::Count(accepted)),
                (
                    "inReviewCount",
                    Value::Count(
                        ids.iter()
                            .filter(|id| views[*id].state == "in-review")
                            .count(),
                    ),
                ),
                (
                    "specifications",
                    related(catalog, "milestone", &r.id, Kind::Specification),
                ),
            ])
        })),
        ["specs"] => Value::list(typed(Kind::Specification).map(|r| {
            reference_sections(
                r,
                &[
                    "Requirements",
                    "Constraints",
                    "Exclusions",
                    "Technical references",
                ],
            )
        })),
        ["plans"] => Value::list(
            typed(Kind::Plan).map(|r| reference_sections(r, &["Steps", "Scope", "Verification"])),
        ),
        ["plan", id] => {
            let plan = record(id)?;
            if plan.kind != Kind::Plan {
                return Err(format!("{id} is not a plan"));
            }
            Value::object([
                (
                    "plan",
                    reference_sections(plan, &["Steps", "Scope", "Verification"]),
                ),
                ("specification", summary(&records[plan.fields["spec"]])),
                (
                    "repositories",
                    Value::list(plan.list("repositories").map(Value::text)),
                ),
                ("tasks", related(catalog, "plan", id, Kind::Task)),
            ])
        }
        ["tasks"] => tasks(None),
        [state @ ("ready" | "blocked" | "in-review")] => tasks(Some(state)),
        ["tasks", "--state", state]
            if matches!(
                *state,
                "ready"
                    | "blocked"
                    | "in-review"
                    | "continuity"
                    | "accepted"
                    | "cancelled"
                    | "completion-unverified"
            ) =>
        {
            tasks(Some(state))
        }
        ["task", id] | ["explain", id] => task(record(id)?, task_row(id)?),
        ["record", id] => summary(record(id)?),
        ["execution"] => Value::object([
            ("tasks", tasks(None)),
            (
                "selected",
                catalog.next().map_or(Value::Null, |id| {
                    execution_context(catalog, bindings, &records[id], &views[id])
                }),
            ),
        ]),
        ["next"] => catalog
            .next()
            .map_or(Value::Null, |id| task(&records[id], &views[id])),
        ["context", id] => execution_context(catalog, bindings, record(id)?, task_row(id)?),
        _ => return Err("unknown command or arguments (see --help)".to_owned()),
    };
    Ok(result)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn escaping_covers_quotes_unicode_controls_and_backslashes() {
        let mut output = String::new();
        Value::text("A\"\\\n\u{7} Hà Nội").json(&mut output);
        assert_eq!(output, r#""A\"\\\u000a\u0007 Hà Nội""#);
    }
}
