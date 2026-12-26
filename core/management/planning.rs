use crate::management::readiness::{assess_index, is_name, is_task_id, Readiness, Task};
use crate::shared::sha256::hex;
use std::collections::{BTreeMap, BTreeSet};

const MARKER: &str = "<!-- cirnet-planning-v1";
const END: &str = "-->";

const PROJECT: &[&str] = &["repositories"];
const REPOSITORY: &[&str] = &["project", "origin", "revision", "binding"];
const ROADMAP: &[&str] = &["project"];
const MILESTONE: &[&str] = &["roadmap", "order", "depends"];
const SPEC: &[&str] = &["milestone"];
const PLAN: &[&str] = &["spec", "repositories"];
const TASK: &[&str] = &[
    "plan",
    "repositories",
    "priority",
    "depends",
    "scope",
    "replaces",
];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    Project,
    Repository,
    Roadmap,
    Milestone,
    Specification,
    Plan,
    Task,
    Decision,
    Issue,
    Reference,
}

impl Kind {
    pub fn name(self) -> &'static str {
        match self {
            Self::Project => "project",
            Self::Repository => "repository",
            Self::Roadmap => "roadmap",
            Self::Milestone => "milestone",
            Self::Specification => "specification",
            Self::Plan => "plan",
            Self::Task => "task",
            Self::Decision => "decision",
            Self::Issue => "issue",
            Self::Reference => "reference",
        }
    }

    fn fields(self) -> &'static [&'static str] {
        match self {
            Self::Project => PROJECT,
            Self::Repository => REPOSITORY,
            Self::Roadmap => ROADMAP,
            Self::Milestone => MILESTONE,
            Self::Specification => SPEC,
            Self::Plan => PLAN,
            Self::Task => TASK,
            _ => &[],
        }
    }

    fn required_sections(self) -> &'static [&'static str] {
        match self {
            Self::Project | Self::Roadmap => &["Objective"],
            Self::Milestone => &["Objective", "Acceptance criteria"],
            Self::Specification => &[
                "Requirements",
                "Constraints",
                "Exclusions",
                "Technical references",
            ],
            Self::Plan => &["Steps", "Scope", "Verification"],
            Self::Task => &[
                "Objective",
                "Requirements",
                "Approved decisions",
                "Scope & constraints",
                "Acceptance criteria",
                "Rules and Skills",
                "Stop conditions",
            ],
            _ => &[],
        }
    }
}

#[derive(Debug)]
pub struct Record<'a> {
    pub id: String,
    pub kind: Kind,
    pub path: &'a str,
    pub title: &'a str,
    pub status: &'a str,
    pub digest: String,
    pub scope_digest: String,
    pub execution_digest: Option<String>,
    pub archived: bool,
    pub fields: BTreeMap<&'a str, &'a str>,
    pub sections: BTreeMap<&'a str, &'a str>,
    pub approval: Option<String>,
    pub acceptance: Option<String>,
}

impl Record<'_> {
    pub fn field(&self, key: &str) -> Option<&str> {
        self.fields.get(key).copied()
    }

    pub fn list(&self, key: &str) -> impl Iterator<Item = &str> {
        self.field(key)
            .filter(|value| *value != "none")
            .into_iter()
            .flat_map(|value| value.split(','))
    }
}

#[derive(Debug, PartialEq, Eq)]
pub struct TaskView {
    pub state: &'static str,
    pub blockers: Vec<String>,
    pub milestone: Option<String>,
    pub accepted: bool,
    pub prerequisites_met: bool,
    order: u32,
    priority: u32,
}

pub struct Catalog<'a> {
    pub revision: &'a str,
    pub records: BTreeMap<String, Record<'a>>,
    pub tasks: BTreeMap<String, TaskView>,
    pub milestone_tasks: BTreeMap<String, Vec<String>>,
}

fn legacy_id(prefix: &str, name: &str) -> bool {
    name.strip_prefix(prefix)
        .is_some_and(|number| number.len() == 3 && number.bytes().all(|byte| byte.is_ascii_digit()))
}

fn discover(path: &str) -> Result<Option<(Kind, String)>, String> {
    let relative = path.strip_prefix("archive/").unwrap_or(path);
    if matches!(relative, "project-state.md" | "roadmap.md") {
        return Ok(Some((Kind::Reference, relative.to_owned())));
    }
    let (directory, name) = relative.rsplit_once('/').unwrap_or(("", relative));
    let kind = match directory {
        "tasks" => Kind::Task,
        "decisions" => Kind::Decision,
        "known-issues" => Kind::Issue,
        "planning/projects" => Kind::Project,
        "planning/repositories" => Kind::Repository,
        "planning/roadmaps" => Kind::Roadmap,
        "planning/milestones" => Kind::Milestone,
        "planning/specs" => Kind::Specification,
        "planning/plans" => Kind::Plan,
        _ if directory.starts_with("planning/") => {
            return Err(format!("unknown planning path {path}"))
        }
        _ => return Ok(None),
    };
    if kind == Kind::Task && matches!(name, "README.md" | "template.md") {
        return Ok(None);
    }
    let id = name.strip_suffix(".md").unwrap_or("").to_ascii_uppercase();
    let valid = match kind {
        Kind::Task => is_task_id(&id),
        Kind::Decision => legacy_id("DEC-", &id),
        Kind::Issue => legacy_id("ISSUE-", &id),
        _ => id.len() <= 64 && is_name(&id),
    };
    if !valid {
        return Err(format!("invalid record identity at {path}"));
    }
    Ok(Some((kind, id)))
}

fn markdown_sections(markdown: &str, strict: bool) -> Result<BTreeMap<&str, &str>, String> {
    let mut starts = Vec::new();
    let mut offset = 0;
    let mut fence = None;
    for line in markdown.split_inclusive('\n') {
        let trimmed = line.trim();
        let leader = trimmed.as_bytes().first().copied();
        if let Some(character @ (b'\x60' | b'~')) = leader {
            let width = trimmed
                .bytes()
                .take_while(|byte| *byte == character)
                .count();
            match fence {
                Some((opener, min))
                    if character == opener
                        && width >= min
                        && trimmed[width..].trim().is_empty() =>
                {
                    fence = None
                }
                None if width >= 3 => fence = Some((character, width)),
                _ => {}
            }
        }
        if fence.is_none() {
            if let Some(heading) = trimmed
                .strip_prefix("## ")
                .filter(|_| line.starts_with("## "))
            {
                let name = heading
                    .split_once(". ")
                    .filter(|(index, _)| {
                        !index.is_empty() && index.bytes().all(|byte| byte.is_ascii_digit())
                    })
                    .map_or(heading, |(_, name)| name);
                starts.push((name, offset, offset + line.len()));
            }
        }
        offset += line.len();
    }
    let mut sections = BTreeMap::new();
    for (index, &(name, _, start)) in starts.iter().enumerate() {
        let end = starts
            .get(index + 1)
            .map_or(markdown.len(), |(_, offset, _)| *offset);
        if sections.insert(name, markdown[start..end].trim()).is_some() && strict {
            return Err(format!("duplicate Markdown section {name}"));
        }
    }
    Ok(sections)
}

fn field<'a>(text: &'a str, prefix: &str) -> Result<Option<&'a str>, String> {
    let mut matches = text
        .lines()
        .filter_map(|line| line.strip_prefix(prefix))
        .map(str::trim);
    let result = matches.next();
    if matches.next().is_some() {
        return Err(format!("duplicate field {prefix}"));
    }
    Ok(result)
}

fn metadata(markdown: &str, kind: Kind) -> Result<BTreeMap<&str, &str>, String> {
    let mut fields = BTreeMap::new();
    let mut markers = markdown
        .lines()
        .enumerate()
        .filter(|(_, line)| *line == MARKER);
    let Some((index, _)) = markers.next() else {
        return Ok(fields);
    };
    if markers.next().is_some()
        || index == 0
        || markdown
            .lines()
            .take(index)
            .skip(1)
            .any(|line| !line.trim().is_empty())
        || kind.fields().is_empty()
    {
        return Err("planning metadata must appear once just below the title".to_owned());
    }
    for line in markdown.lines().skip(index + 1) {
        if line == END {
            return if fields.len() == kind.fields().len() {
                Ok(fields)
            } else {
                Err("missing required planning fields".to_owned())
            };
        }
        let (key, value) = line
            .split_once('=')
            .ok_or("expected a planning key=value line")?;
        if !kind.fields().contains(&key)
            || value.is_empty()
            || value.trim() != value
            || value.chars().any(char::is_control)
            || fields.insert(key, value).is_some()
        {
            return Err(format!("invalid or duplicate planning field {key}"));
        }
    }
    Err("unterminated planning metadata".to_owned())
}

fn is_digest(value: &str, length: usize) -> bool {
    value.len() == length
        && value
            .bytes()
            .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
}

fn parse_record<'a>(
    path: &'a str,
    markdown: &'a str,
    kind: Kind,
    id: String,
    bytes: &[u8],
) -> Result<Record<'a>, String> {
    let heading = markdown
        .lines()
        .next()
        .unwrap_or("")
        .trim_start_matches('#')
        .trim();
    let archive = path.starts_with("archive/");
    let fields = metadata(markdown, kind)?;
    if heading.is_empty()
        || (kind != Kind::Reference && heading.split_ascii_whitespace().next() != Some(&id))
    {
        return Err("heading does not match path identity".to_owned());
    }
    let sections = markdown_sections(markdown, !fields.is_empty())?;
    if (!fields.is_empty()
        || !matches!(
            kind,
            Kind::Task | Kind::Decision | Kind::Issue | Kind::Reference
        ))
        && (fields.is_empty()
            || kind
                .required_sections()
                .iter()
                .any(|name| sections.get(name).is_none_or(|body| body.is_empty())))
    {
        return Err("missing required planning metadata or Markdown sections".to_owned());
    }
    let status = match kind {
        Kind::Task => {
            let header = sections.get("Metadata").ok_or("task lacks Metadata")?;
            if field(header, "- Task ID: ")? != Some(&id) {
                return Err("Metadata Task ID does not match path identity".to_owned());
            }
            let status = field(header, "- Status: ")?.ok_or("task lacks Status")?;
            match status {
                "APPROVED" | "IN_PROGRESS" | "IN_REVIEW" | "BLOCKED" if !archive => {}
                "COMPLETED" | "CANCELLED" => {}
                _ => return Err("invalid task lifecycle or placement".to_owned()),
            }
            if fields.is_empty() && !archive && matches!(status, "COMPLETED" | "CANCELLED") {
                return Err("legacy terminal task must be archived".to_owned());
            }
            status
        }
        Kind::Decision => legacy_lifecycle(
            markdown,
            "- Lifecycle: ",
            archive,
            &["ACTIVE"],
            &["SUPERSEDED", "RETIRED"],
        )?,
        Kind::Issue => legacy_lifecycle(
            markdown,
            "- Status: ",
            archive,
            &["OPEN", "INVESTIGATING", "IN_PROGRESS", "BLOCKED"],
            &["RESOLVED", "CLOSED"],
        )?,

        _ => "RECORDED",
    };
    Ok(Record {
        id,
        kind,
        path,
        title: heading,
        status,
        digest: hex(bytes),
        execution_digest: (kind == Kind::Task).then(|| execution_digest(markdown, status)),
        archived: archive,
        fields,
        sections,
        scope_digest: String::new(),
        approval: None,
        acceptance: None,
    })
}

// Lifecycle-only transitions do not invalidate evidence for the same approved work.
fn execution_digest(markdown: &str, status: &str) -> String {
    let mut body = String::with_capacity(markdown.len());
    let mut metadata = false;
    let status_line = format!("- Status: {status}");
    for line in markdown.split_inclusive('\n') {
        if line.starts_with("## ") {
            metadata = matches!(line.trim_end(), "## Metadata" | "## 1. Metadata");
        }
        if metadata && line.trim_end() == status_line {
            body.push_str("- Status: <lifecycle>");
            body.push_str(&line[line.trim_end().len()..]);
        } else {
            body.push_str(line);
        }
    }
    hex(body.as_bytes())
}

fn refs<'a>(record: &'a Record<'a>, key: &str, empty: bool) -> Result<BTreeSet<&'a str>, String> {
    let mut seen = BTreeSet::new();
    for item in record.list(key) {
        if !is_name(item) || !seen.insert(item) {
            return Err(format!(
                "{} has malformed or duplicate {key} references",
                record.id
            ));
        }
    }
    if seen.is_empty() && !empty {
        return Err(format!("{} requires {key}", record.id));
    }
    Ok(seen)
}

fn number(record: &Record<'_>, key: &str) -> Result<u32, String> {
    let value = record.field(key).unwrap_or("");
    value
        .parse::<u32>()
        .ok()
        .filter(|number| number.to_string() == value)
        .ok_or_else(|| format!("{} requires an unsigned canonical {key}", record.id))
}

fn link<'a>(
    records: &'a BTreeMap<String, Record<'a>>,
    record: &Record<'_>,
    key: &str,
    kind: Kind,
) -> Result<&'a Record<'a>, String> {
    let value = record.field(key).unwrap_or("");
    records
        .get(value)
        .filter(|r| r.kind == kind)
        .ok_or_else(|| format!("{} has missing or invalid {key} {value}", record.id))
}

fn safe_repository_scope(path: &str) -> bool {
    !path.is_empty()
        && path.split('/').all(|part| {
            !matches!(part, "" | "." | "..")
                && !part.eq_ignore_ascii_case(".git")
                && part
                    .bytes()
                    .all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b))
        })
}

fn validate_relationships(records: &BTreeMap<String, Record<'_>>) -> Result<(), String> {
    let mut milestone_graph = BTreeMap::new();
    let mut orders = BTreeSet::new();
    for record in records.values().filter(|r| !r.fields.is_empty()) {
        match record.kind {
            Kind::Project => {
                let owners = refs(record, "repositories", false)?;
                for id in owners {
                    if records
                        .get(id)
                        .filter(|r| r.kind == Kind::Repository)
                        .and_then(|r| r.field("project"))
                        != Some(&record.id)
                    {
                        return Err(format!("{} has invalid repository {id}", record.id));
                    }
                }
            }
            Kind::Repository => {
                let project = link(records, record, "project", Kind::Project)?;
                let binding = record.field("binding").unwrap_or("");
                let revision = record.field("revision").unwrap_or("");
                let origin = record.field("origin").unwrap_or("");
                if !project.list("repositories").any(|id| id == record.id)
                    || !safe_repository_scope(binding)
                    || !is_digest(revision, 40)
                    || !(origin.starts_with("https://") || origin.starts_with("fixture:"))
                    || origin.chars().any(char::is_whitespace)
                {
                    return Err(format!("{} has invalid repository binding", record.id));
                }
            }
            Kind::Roadmap => {
                link(records, record, "project", Kind::Project)?;
            }
            Kind::Milestone => {
                let roadmap = link(records, record, "roadmap", Kind::Roadmap)?;
                if !orders.insert((&roadmap.id, number(record, "order")?)) {
                    return Err(format!(
                        "{} duplicates an order in {}",
                        record.id, roadmap.id
                    ));
                }
                let dependencies = refs(record, "depends", true)?;
                for id in &dependencies {
                    if records
                        .get(*id)
                        .filter(|r| r.kind == Kind::Milestone)
                        .and_then(|r| r.field("roadmap"))
                        != Some(&roadmap.id)
                    {
                        return Err(format!(
                            "{} has invalid milestone prerequisite {id}",
                            record.id
                        ));
                    }
                }
                milestone_graph.insert(record.id.as_str(), graph_node(record, dependencies, false));
            }
            Kind::Specification => {
                link(records, record, "milestone", Kind::Milestone)?;
            }
            Kind::Plan => {
                let spec = link(records, record, "spec", Kind::Specification)?;
                let milestone = link(records, spec, "milestone", Kind::Milestone)?;
                let roadmap = link(records, milestone, "roadmap", Kind::Roadmap)?;
                let project = link(records, roadmap, "project", Kind::Project)?;
                if !refs(record, "repositories", false)?.is_subset(&refs(
                    project,
                    "repositories",
                    false,
                )?) {
                    return Err(format!(
                        "{} includes repositories outside its project",
                        record.id
                    ));
                }
            }
            Kind::Task => {
                let plan = link(records, record, "plan", Kind::Plan)?;
                let repositories = refs(record, "repositories", false)?;
                if !repositories.is_subset(&refs(plan, "repositories", false)?) {
                    return Err(format!(
                        "{} includes repositories outside its plan",
                        record.id
                    ));
                }
                number(record, "priority")?;
                let mut scoped = BTreeSet::new();
                let mut targets = BTreeSet::new();
                for scope in record.list("scope") {
                    let (id, path) = scope
                        .split_once(':')
                        .ok_or("scope must name repository:path")?;
                    if !repositories.contains(id)
                        || !safe_repository_scope(path)
                        || !targets.insert(scope)
                    {
                        return Err(format!(
                            "{} contains invalid or duplicate writable scope",
                            record.id
                        ));
                    }
                    scoped.insert(id);
                }
                if repositories != scoped {
                    return Err(format!(
                        "{} needs scope for all affected repositories",
                        record.id
                    ));
                }
                refs(record, "depends", true)?;
                if record.field("replaces") != Some("none") {
                    if !record.list("replaces").all(is_name) || record.list("replaces").count() != 1
                    {
                        return Err(format!("{} has invalid replacement identity", record.id));
                    }
                    let original = link(records, record, "replaces", Kind::Task)?;
                    if original.status != "CANCELLED"
                        || original.field("plan") != record.field("plan")
                        || original.field("scope") != record.field("scope")
                    {
                        return Err(format!(
                            "{} has no cancelled prerequisite with matching scope",
                            record.id
                        ));
                    }
                }
            }
            _ => {}
        }
    }
    crate::management::readiness::verify_graph(&milestone_graph)
        .map(|_| ())
        .map_err(|error| format!("invalid milestone graph {error:?}"))
}

fn graph_node<'a>(
    record: &'a Record<'a>,
    dependencies: BTreeSet<&'a str>,
    accepted: bool,
) -> Task<'a> {
    Task {
        id: &record.id,
        status: record.status,
        repository: "",
        milestone: "",
        evidence: None,
        accepted,
        archived: record.archived,
        dependencies,
    }
}

impl<'a> Catalog<'a> {
    pub fn load(revision: &'a str, files: &'a BTreeMap<String, Vec<u8>>) -> Result<Self, String> {
        let mut records = BTreeMap::new();
        for (path, bytes) in files {
            let Some((kind, id)) = discover(path)? else {
                continue;
            };
            let markdown =
                std::str::from_utf8(bytes).map_err(|_| format!("{path} is not UTF-8"))?;
            let record = parse_record(path, markdown, kind, id.clone(), bytes)
                .map_err(|error| format!("{path}: {error}"))?;
            if records.insert(id.clone(), record).is_some() {
                return Err(format!("duplicate record {id}"));
            }
        }
        validate_relationships(&records)?;
        let scopes = records
            .values()
            .filter(|r| matches!(r.kind, Kind::Task | Kind::Plan | Kind::Specification))
            .map(|record| (record.id.clone(), scope_fingerprint(record, &records)))
            .collect::<Vec<_>>();
        for (id, digest) in scopes {
            records.get_mut(&id).expect("indexed record").scope_digest = digest;
        }
        if let Some(path) = files.keys().find(|path| path.starts_with("receipts/")) {
            return Err(format!(
                "staged snapshot contains an unrecognized authority receipt {path}"
            ));
        }
        let (tasks, milestone_tasks) = task_views(&records)?;
        Ok(Self {
            revision,
            records,
            tasks,
            milestone_tasks,
        })
    }

    pub fn next(&self) -> Option<&str> {
        self.tasks
            .iter()
            .filter(|(_, task)| task.state == "ready")
            .min_by_key(|(id, task)| (task.order, task.priority, *id))
            .map(|(id, _)| id.as_str())
    }
}

type TaskViews = (BTreeMap<String, TaskView>, BTreeMap<String, Vec<String>>);

fn task_views(records: &BTreeMap<String, Record<'_>>) -> Result<TaskViews, String> {
    let mut normal_graph = BTreeMap::new();
    let mut replacements = BTreeMap::new();
    let mut milestones = BTreeMap::<String, Vec<String>>::new();
    for record in records.values().filter(|r| r.kind == Kind::Task) {
        normal_graph.insert(
            record.id.as_str(),
            graph_node(
                record,
                refs(record, "depends", true)?,
                record.acceptance.is_some(),
            ),
        );
        if let Some(plan) = record.field("plan") {
            let spec = records[plan].fields["spec"];
            let milestone = records[spec].fields["milestone"];
            milestones
                .entry(milestone.to_owned())
                .or_default()
                .push(record.id.clone());
        }
        if let Some(replaced) = record.field("replaces").filter(|id| *id != "none") {
            if replacements.insert(replaced, record).is_some() {
                return Err(format!("competing replacements for {replaced}"));
            }
        }
    }
    crate::management::readiness::verify_graph(&normal_graph)
        .map_err(|error| format!("invalid task graph {error:?}"))?;
    let mut effective = normal_graph;
    for task in effective.values_mut() {
        task.dependencies = task
            .dependencies
            .iter()
            .map(|id| {
                replacements
                    .get(id)
                    .filter(|r| r.approval.is_some())
                    .map_or(*id, |r| r.id.as_str())
            })
            .collect();
    }
    let gates = milestone_gates(records, &effective, &milestones, &replacements)?;
    let assessment = assess_index(&effective)
        .map_err(|error| format!("invalid effective task graph {error:?}"))?;

    let mut views = BTreeMap::new();
    for row in assessment.rows() {
        let record = &records[row.id];
        let mut view = TaskView {
            state: "blocked",
            blockers: Vec::new(),
            milestone: None,
            accepted: row.accepted,
            prerequisites_met: false,
            order: u32::MAX,
            priority: u32::MAX,
        };
        if let Some(plan_id) = record.field("plan") {
            let plan = &records[plan_id];
            let spec = &records[plan.fields["spec"]];
            let milestone = &records[spec.fields["milestone"]];
            view.milestone = Some(milestone.id.clone());
            view.order = number(milestone, "order")?;
            view.priority = number(record, "priority")?;
            for source in [record, plan, spec] {
                if source.approval.is_none() {
                    view.blockers
                        .push(format!("{} has no verified scope approval", source.id));
                }
            }
            for dep in milestone.list("depends") {
                if !gates[dep] {
                    view.blockers
                        .push(format!("milestone {dep} has no complete accepted task set"));
                }
            }
        } else {
            view.blockers
                .push("unresolved planning, repository, scope and dependency mappings".to_owned());
        }
        for dep in &row.blocking_dependencies {
            view.blockers.push(format!(
                "prerequisite {dep} lacks verified accepted completion"
            ));
        }
        view.prerequisites_met = view.blockers.is_empty();
        view.state = match row.status {
            "COMPLETED" if row.accepted => "accepted",
            "COMPLETED" => {
                view.blockers.push(
                    "historical or submitted completion has no verified acceptance evidence"
                        .to_owned(),
                );
                "completion-unverified"
            }
            "CANCELLED" => "cancelled",
            "IN_PROGRESS" => {
                view.blockers
                    .push("resume through Task Continuity before implementing".to_owned());
                "continuity"
            }
            "IN_REVIEW" => "in-review",
            "APPROVED" if row.readiness == Readiness::Ready && view.blockers.is_empty() => "ready",
            "BLOCKED" => {
                view.blockers
                    .push("official lifecycle is BLOCKED".to_owned());
                "blocked"
            }
            _ => "blocked",
        };
        views.insert(record.id.clone(), view);
    }
    Ok((views, milestones))
}

fn milestone_gates<'a>(
    records: &'a BTreeMap<String, Record<'a>>,
    tasks: &BTreeMap<&'a str, Task<'a>>,
    membership: &BTreeMap<String, Vec<String>>,
    replacements: &BTreeMap<&str, &Record<'_>>,
) -> Result<BTreeMap<&'a str, bool>, String> {
    let mut combined = tasks.clone();
    let mut milestones = BTreeSet::new();
    for record in records.values().filter(|r| r.kind == Kind::Milestone) {
        let mut dependencies = refs(record, "depends", true)?;
        if let Some(members) = membership.get(&record.id) {
            for id in members {
                dependencies.insert(records[id].id.as_str());
                // Include cross-milestone task edges in the same graph. This
                // catches deadlocks that neither individual graph can detect.
                combined
                    .get_mut(id.as_str())
                    .expect("indexed member")
                    .dependencies
                    .extend(record.list("depends"));
            }
        }
        milestones.insert(record.id.as_str());
        combined.insert(&record.id, graph_node(record, dependencies, false));
    }
    let order = crate::management::readiness::verify_graph(&combined)
        .map_err(|error| format!("invalid combined planning graph {error:?}"))?;
    let mut gates = BTreeMap::new();
    for id in order.into_iter().filter(|id| milestones.contains(id)) {
        let milestone = &records[id];
        let accepted = |task: &str| {
            records[task].acceptance.is_some()
                || replacements
                    .get(task)
                    .is_some_and(|r| r.approval.is_some() && r.acceptance.is_some())
        };
        let complete = milestone.list("depends").all(|dep| gates[dep])
            && membership
                .get(id)
                .is_some_and(|members| members.iter().all(|task| accepted(task)));
        gates.insert(id, complete);
    }
    Ok(gates)
}

fn legacy_lifecycle<'a>(
    markdown: &'a str,
    prefix: &str,
    archived: bool,
    live: &[&str],
    historical: &[&str],
) -> Result<&'a str, String> {
    let first_section = markdown.split("\n## ").next().unwrap_or(markdown);
    let value = field(first_section, prefix)?.ok_or_else(|| format!("missing {prefix}"))?;
    let token = value
        .split(|c: char| !(c.is_ascii_uppercase() || c == '_'))
        .next()
        .unwrap_or("");
    if (if archived { historical } else { live }).contains(&token) {
        Ok(token)
    } else {
        Err(format!("invalid lifecycle placement for {token}"))
    }
}

fn scope_fingerprint(record: &Record<'_>, records: &BTreeMap<String, Record<'_>>) -> String {
    let mut owners = BTreeSet::new();
    let mut current = record;
    while let Some(parent) = ["plan", "spec", "milestone", "roadmap", "project"]
        .iter()
        .find_map(|key| current.field(key))
    {
        current = &records[parent];
        owners.insert(parent);
    }
    owners.extend(record.list("repositories"));
    if let Some(plan) = record.field("plan") {
        owners.extend(records[plan].list("repositories"));
    }
    let mut scope = String::from("cirnet-planning-scope-v1\n");
    for id in owners {
        scope.push_str(id);
        scope.push(' ');
        scope.push_str(&records[id].digest);
        scope.push('\n');
    }
    hex(scope.as_bytes())
}
