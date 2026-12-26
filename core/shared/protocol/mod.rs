use std::fmt::Write as _;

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
