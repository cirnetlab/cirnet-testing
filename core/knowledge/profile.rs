//! Portable profile schema shared by toolkit and product checks.
use std::collections::{BTreeMap, BTreeSet};
use std::path::PathBuf;

pub(super) fn portable_component(name: &str) -> bool {
    let device = name
        .split('.')
        .next()
        .unwrap()
        .trim_end_matches(' ')
        .to_ascii_lowercase();
    let reserved = matches!(
        device.as_str(),
        "con" | "prn" | "aux" | "nul" | "conin$" | "conout$"
    ) || device
        .strip_prefix("com")
        .or_else(|| device.strip_prefix("lpt"))
        .is_some_and(|number| {
            matches!(
                number,
                "1" | "2" | "3" | "4" | "5" | "6" | "7" | "8" | "9" | "¹" | "²" | "³"
            )
        });
    !reserved
        && !name.ends_with([' ', '.'])
        && !name.contains(|ch: char| ch.is_control() || "<>:\"\\|?*".contains(ch))
}

pub(super) fn valid_skill_name(name: &str) -> bool {
    (1..=64).contains(&name.len())
        && name
            .bytes()
            .all(|byte| byte.is_ascii_lowercase() || byte.is_ascii_digit() || byte == b'-')
        && !name.starts_with('-')
        && !name.ends_with('-')
        && !name.contains("--")
}

pub(super) struct KnowledgeProfile {
    pub primary: PathBuf,
    pub translation: Option<PathBuf>,
    pub skills: PathBuf,
    pub defaults: BTreeSet<String>,
    pub workflow: Option<PathBuf>,
}

impl KnowledgeProfile {
    pub fn parse(text: &str) -> Result<Self, &'static str> {
        if text.len() > 16384 {
            return Err("knowledge profile exceeds its size limit");
        }
        let mut rows = text
            .lines()
            .filter(|line| !line.is_empty() && !line.starts_with('#'));
        if rows.next() != Some("version\t1") {
            return Err("unsupported knowledge profile version");
        }
        let relative = |path: &str| {
            path.split('/').all(|part| {
                !part.is_empty()
                    && portable_component(part)
                    && part
                        .bytes()
                        .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'-' | b'_'))
            })
        };
        let overlaps = |left: &str, right: &str| {
            let left = left.to_ascii_lowercase();
            let right = right.to_ascii_lowercase();
            left == right
                || left.starts_with(&format!("{right}/"))
                || right.starts_with(&format!("{left}/"))
        };
        let values: Vec<_> = rows.next().unwrap_or_default().split('\t').collect();
        let (en, vi) = match values.as_slice() {
            ["languages", en, vi] => (*en, Some(*vi)),
            ["languages", en] => (*en, None),
            _ => return Err("expected one or two repository-relative language roots"),
        };
        if !relative(en) || vi.is_some_and(|root| !relative(root) || overlaps(en, root)) {
            return Err("expected two distinct non-overlapping repository-relative language roots");
        }
        let mut kinds = BTreeMap::new();
        let mut defaults = BTreeSet::new();
        let mut workflow = None;
        let mut stages = BTreeSet::new();
        for row in rows {
            let fields: Vec<_> = row.split('\t').collect();
            match fields.as_slice() {
                ["kind", name, path]
                    if valid_skill_name(name)
                        && *name != "instructions"
                        && relative(path)
                        && !kinds.contains_key(name)
                        && !kinds
                            .values()
                            .any(|existing: &&str| overlaps(existing, path)) =>
                {
                    kinds.insert(*name, *path);
                }
                ["workspace", "selected" | "registry", "toolchains", "pinned", id]
                    if workflow.is_none() && valid_skill_name(id) && portable_component(id) =>
                {
                    workflow = Some(*id);
                }
                ["stage", id]
                    if workflow.is_some() && valid_skill_name(id) && stages.insert(*id) => {}
                ["default-skill", name]
                    if valid_skill_name(name)
                        && name.starts_with("cirnet-")
                        && defaults.insert((*name).to_owned()) => {}
                _ => return Err("invalid or duplicate knowledge profile row"),
            }
        }
        let skills = kinds
            .remove("skills")
            .ok_or("knowledge profile must declare a skills directory")?;
        let workflow = match workflow {
            Some(id) if stages.len() >= 2 && kinds.contains_key("workflows") => {
                Some(PathBuf::from(kinds["workflows"]).join(format!("{id}.md")))
            }
            Some(_) => return Err("workspace requires workflows and at least two distinct stages"),
            None => None,
        };
        Ok(Self {
            workflow,
            primary: PathBuf::from(en),
            translation: vi.map(PathBuf::from),
            skills: PathBuf::from(skills),
            defaults,
        })
    }
}

#[cfg(test)]
#[test]
fn profile_contract() {
    let cases = include_str!("../../profiles/schema/conformance.tsv");
    for case in cases.lines() {
        let (expected, rows) = case.split_once('|').unwrap();
        assert_eq!(
            KnowledgeProfile::parse(&rows.replace('|', "\n")).is_ok(),
            expected == "valid",
            "{case}"
        );
    }
}
