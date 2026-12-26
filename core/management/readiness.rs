//! CIRNET native planning and task management.

pub mod planning;
pub mod quality;
pub mod queries;
#[path = "../../../hooks/sha256.rs"]
mod sha256;
pub mod snapshot;

use std::collections::{BTreeMap, BTreeSet, VecDeque};

#[derive(Clone, Copy)]
pub struct Input<'a> {
    markdown: &'a str,
    archived: bool,
}

impl<'a> Input<'a> {
    pub fn operational(markdown: &'a str) -> Self {
        Self {
            markdown,
            archived: false,
        }
    }

    pub fn historical(markdown: &'a str) -> Self {
        Self {
            markdown,
            archived: true,
        }
    }
}

#[derive(Debug, PartialEq, Eq)]
pub enum AssessError<'a> {
    Metadata {
        task: Option<&'a str>,
        reason: &'static str,
    },
    DuplicateId(&'a str),
    MissingDependency {
        task: &'a str,
        dependency: &'a str,
    },
    SelfDependency(&'a str),
    Cycle,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Readiness {
    Ready,
    Blocked,
    Completed,
    Inactive,
}

impl Readiness {
    fn value(&self) -> &'static str {
        match self {
            Self::Ready => "ready",
            Self::Blocked => "blocked",
            Self::Completed => "completed",
            Self::Inactive => "inactive",
        }
    }
}

#[derive(Clone)]
struct Task<'a> {
    id: &'a str,
    status: &'a str,
    repository: &'a str,
    milestone: &'a str,
    evidence: Option<&'a str>,
    accepted: bool,
    archived: bool,
    dependencies: BTreeSet<&'a str>,
}

#[derive(Debug)]
pub struct Row<'a> {
    pub id: &'a str,
    pub status: &'a str,
    pub repository: &'a str,
    pub milestone: &'a str,
    pub evidence: Option<&'a str>,
    pub accepted: bool,
    pub archived: bool,
    pub readiness: Readiness,
    pub blocking_dependencies: Vec<&'a str>,
}

#[derive(Debug)]
pub struct Assessment<'a> {
    rows: Vec<Row<'a>>,
}

impl<'a> Assessment<'a> {
    pub fn rows(&self) -> &[Row<'a>] {
        &self.rows
    }

    pub fn to_json(&self) -> String {
        let mut json = String::from("{\"schemaVersion\":1,\"tasks\":[");
        for (index, row) in self.rows.iter().enumerate() {
            if index != 0 {
                json.push(',');
            }
            // All interpolated strings are restricted to validated ASCII tokens.
            let evidence = match row.evidence {
                Some(path) => format!("\"{path}\""),
                None => "null".to_owned(),
            };
            let blocked_by = row
                .blocking_dependencies
                .iter()
                .map(|id| format!("\"{id}\""))
                .collect::<Vec<_>>()
                .join(",");
            json.push_str(&format!(
                "{{\"id\":\"{}\",\"status\":\"{}\",\"repository\":\"{}\",\"milestone\":\"{}\",\
                 \"ownerAccepted\":{},\"archived\":{},\"acceptanceEvidence\":{},\"readiness\":\"{}\",\
                 \"blockingDependencies\":[{}]}}",
                row.id, row.status, row.repository, row.milestone, row.accepted, row.archived,
                evidence, row.readiness.value(), blocked_by,
            ));
        }
        json.push_str("]}");
        json
    }
}

fn is_task_id(value: &str) -> bool {
    value
        .strip_prefix("NV-")
        .is_some_and(|number| number.len() == 3 && number.bytes().all(|byte| byte.is_ascii_digit()))
}

fn is_name(value: &str) -> bool {
    value
        .as_bytes()
        .first()
        .is_some_and(u8::is_ascii_alphanumeric)
        && value
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || byte == b'-')
}

fn is_evidence_path(value: &str) -> bool {
    value.split('/').all(|part| {
        !matches!(part, "" | "." | "..")
            && part
                .bytes()
                .all(|byte| byte.is_ascii_alphanumeric() || b"._-".contains(&byte))
    })
}

fn parse(input: Input<'_>) -> Result<Task<'_>, AssessError<'_>> {
    const FIELDS: [&str; 7] = [
        "Task ID",
        "Status",
        "Owner acceptance",
        "Depends on",
        "Repository",
        "Milestone",
        "Acceptance evidence",
    ];
    let mut lines = input.markdown.lines();
    let id = lines
        .next()
        .and_then(|heading| heading.strip_prefix("# "))
        .and_then(|title| title.split_ascii_whitespace().next())
        .filter(|id| is_task_id(id))
        .ok_or(AssessError::Metadata {
            task: None,
            reason: "expected a task heading with a canonical NV ID",
        })?;
    let invalid = |reason| AssessError::Metadata {
        task: Some(id),
        reason,
    };

    if lines.find(|line| !line.is_empty()) != Some("## 1. Metadata") {
        return Err(invalid(
            "expected the Metadata section immediately after the title",
        ));
    }
    let mut fields = BTreeMap::new();
    for line in lines
        .take_while(|line| !line.starts_with('#'))
        .filter(|line| !line.is_empty())
    {
        let (name, value) = line
            .strip_prefix("- ")
            .and_then(|line| line.split_once(": "))
            .ok_or_else(|| invalid("invalid metadata field"))?;
        if !FIELDS.contains(&name) || value.is_empty() || fields.insert(name, value).is_some() {
            return Err(invalid("unknown, empty or duplicate metadata field"));
        }
    }
    if fields.len() != FIELDS.len() || fields["Task ID"] != id {
        return Err(invalid("missing metadata fields or heading ID mismatch"));
    }

    let status = fields["Status"];
    match status {
        "APPROVED" | "IN_PROGRESS" | "IN_REVIEW" | "BLOCKED" if !input.archived => {}
        "COMPLETED" | "CANCELLED" if input.archived => {}
        _ => return Err(invalid("unknown status or invalid archive placement")),
    }
    let accepted = match fields["Owner acceptance"] {
        "ACCEPTED" if status == "COMPLETED" => true,
        "PENDING" if status != "COMPLETED" => false,
        _ => return Err(invalid("owner acceptance conflicts with lifecycle")),
    };
    let evidence = match fields["Acceptance evidence"] {
        "none" if !accepted => None,
        path if path != "none" && is_evidence_path(path) => Some(path),
        _ => {
            return Err(invalid(
                "expected a relative evidence reference for acceptance",
            ))
        }
    };

    let repository = fields["Repository"];
    let milestone = fields["Milestone"];
    if !is_name(repository) || !is_name(milestone) {
        return Err(invalid("invalid repository or milestone token"));
    }

    let mut dependencies = BTreeSet::new();
    if fields["Depends on"] != "none" {
        for dependency in fields["Depends on"].split(',').map(str::trim) {
            if !is_task_id(dependency) || !dependencies.insert(dependency) {
                return Err(invalid("invalid or duplicate dependency ID"));
            }
        }
    }
    Ok(Task {
        id,
        status,
        repository,
        milestone,
        evidence,
        accepted,
        archived: input.archived,
        dependencies,
    })
}

fn verify_graph<'a>(tasks: &BTreeMap<&'a str, Task<'a>>) -> Result<Vec<&'a str>, AssessError<'a>> {
    let mut remaining = BTreeMap::new();
    let mut dependents = BTreeMap::<&str, Vec<&str>>::new();
    for task in tasks.values() {
        remaining.insert(task.id, task.dependencies.len());
        for &dependency in &task.dependencies {
            if dependency == task.id {
                return Err(AssessError::SelfDependency(task.id));
            }
            if !tasks.contains_key(dependency) {
                return Err(AssessError::MissingDependency {
                    task: task.id,
                    dependency,
                });
            }
            dependents.entry(dependency).or_default().push(task.id);
        }
    }

    // Remove prerequisites before evaluating their dependents. A cycle leaves nodes behind.
    let mut queue = remaining
        .iter()
        .filter_map(|(&id, &count)| (count == 0).then_some(id))
        .collect::<VecDeque<_>>();
    let mut order = Vec::with_capacity(tasks.len());
    while let Some(id) = queue.pop_front() {
        order.push(id);
        if let Some(children) = dependents.get(id) {
            for child in children {
                let count = remaining
                    .get_mut(child)
                    .expect("dependent belongs to the index");
                *count -= 1;
                if *count == 0 {
                    queue.push_back(child);
                }
            }
        }
    }
    if order.len() != tasks.len() {
        return Err(AssessError::Cycle);
    }
    Ok(order)
}

/// Adapted from Backlog.md's getTaskReadiness at 236629be. See LICENSE-BACKLOG.
/// CIRNET adds explicit owner acceptance and rejects malformed graphs before returning rows.
pub fn assess<'a>(inputs: &[Input<'a>]) -> Result<Assessment<'a>, AssessError<'a>> {
    let mut tasks = BTreeMap::new();
    for &input in inputs {
        let task = parse(input)?;
        let id = task.id;
        if tasks.insert(id, task).is_some() {
            return Err(AssessError::DuplicateId(id));
        }
    }
    assess_index(&tasks)
}

fn assess_index<'a>(
    tasks: &BTreeMap<&'a str, Task<'a>>,
) -> Result<Assessment<'a>, AssessError<'a>> {
    verify_graph(tasks)?;

    let mut rows = Vec::with_capacity(tasks.len());
    for task in tasks.values() {
        let blocking_dependencies = if task.archived {
            Vec::new()
        } else {
            task.dependencies
                .iter()
                .copied()
                .filter(|id| !tasks[id].accepted)
                .collect::<Vec<_>>()
        };
        let readiness = if task.accepted {
            Readiness::Completed
        } else if task.status == "BLOCKED" || !blocking_dependencies.is_empty() {
            Readiness::Blocked
        } else if task.status == "APPROVED" {
            Readiness::Ready
        } else {
            Readiness::Inactive
        };
        rows.push(Row {
            id: task.id,
            status: task.status,
            repository: task.repository,
            milestone: task.milestone,
            evidence: task.evidence,
            accepted: task.accepted,
            archived: task.archived,
            readiness,
            blocking_dependencies,
        });
    }
    Ok(Assessment { rows })
}
