use crate::{model::blocks_per_second, Machine};
use anyhow::{anyhow, bail, ensure, Result};
use graphql_parser::query::{parse_query, Definition, Selection, Value as GqlValue};
use serde_json::Value;
use std::cmp::Ordering;

#[derive(Debug, Clone, Copy)]
enum Kind {
    Machine,
    Designer,
    Mode,
    Palette,
}
#[derive(Debug, Clone, Copy)]
enum FieldType {
    Integer,
    Number,
    Cycle,
    Version,
    Text,
    Mask,
    Collection(Kind),
}
#[derive(Debug, Clone)]
enum Expr {
    And(Vec<Expr>),
    Or(Vec<Expr>),
    Not(Box<Expr>),
    Compare(String, Vec<(String, Value)>),
    Collection(String, String, Box<Expr>),
}

#[derive(Debug, Clone)]
pub struct MachineFilter(Expr);

impl MachineFilter {
    pub fn parse(input: &str) -> Result<Self> {
        let input = if input.trim().is_empty() {
            "{}"
        } else {
            input.trim()
        };
        ensure!(input.len() <= 16384, "filter is too long (maximum 16 KiB)");
        // Guard the parser itself, not just the compiled tree, against deep nesting.
        let (mut depth, mut quoted, mut escaped) = (0_u32, false, false);
        for ch in input.chars() {
            if quoted {
                if escaped {
                    escaped = false;
                } else if ch == '\\' {
                    escaped = true;
                } else if ch == '"' {
                    quoted = false;
                }
            } else if ch == '"' {
                quoted = true;
            } else if ch == '{' || ch == '[' {
                depth += 1;
                ensure!(depth <= 32, "filter nesting exceeds 32");
            } else if ch == '}' || ch == ']' {
                depth = depth.saturating_sub(1);
            }
        }
        let wrapped = format!("{{ machines(where: {input}) {{ id }} }}");
        let document =
            parse_query::<String>(&wrapped).map_err(|e| anyhow!("invalid GraphQL filter: {e}"))?;
        ensure!(
            document.definitions.len() == 1,
            "expected one filter object"
        );
        let Definition::Operation(graphql_parser::query::OperationDefinition::SelectionSet(set)) =
            &document.definitions[0]
        else {
            bail!("expected a filter object");
        };
        ensure!(set.items.len() == 1, "expected a filter object");
        let Selection::Field(field) = &set.items[0] else {
            bail!("expected a filter object");
        };
        ensure!(
            field.name == "machines" && field.arguments.len() == 1,
            "expected a filter object"
        );
        Ok(Self(compile(
            &to_json(&field.arguments[0].1)?,
            Kind::Machine,
        )?))
    }
    pub fn matches(&self, machine: &Machine) -> bool {
        // Serialization is also the public wire schema, keeping CLI/browser behavior identical.
        serde_json::to_value(machine).is_ok_and(|value| evaluate(&self.0, &value))
    }
}

fn to_json(value: &GqlValue<'_, String>) -> Result<Value> {
    Ok(match value {
        GqlValue::Int(n) => serde_json::json!(n.as_i64().ok_or_else(|| anyhow!("integer out of range"))?),
        GqlValue::Float(n) => Value::Number(
            serde_json::Number::from_f64(*n).ok_or_else(|| anyhow!("number out of range"))?,
        ),
        GqlValue::String(s) => Value::String(s.clone()),
        GqlValue::Boolean(b) => Value::Bool(*b),
        GqlValue::Null => Value::Null,
        GqlValue::List(xs) => Value::Array(xs.iter().map(to_json).collect::<Result<_>>()?),
        GqlValue::Object(xs) => Value::Object(xs.iter().map(|(k, v)| Ok((k.clone(), to_json(v)?))).collect::<Result<_>>()?),
        _ => bail!("filters support numbers, quoted strings, booleans, null, lists and objects; variables are not supported"),
    })
}

fn field_type(kind: Kind, field: &str) -> Result<FieldType> {
    use FieldType::*;
    Ok(match (kind, field) {
        (
            Kind::Machine,
            "id"
            | "creation_date"
            | "source_data_version"
            | "size_x"
            | "size_y"
            | "size_z"
            | "block_count"
            | "entity_count"
            | "direction_count"
            | "movement_mode_count"
            | "minimal_push_limit",
        ) => Integer,
        (
            Kind::Machine,
            "name"
            | "source_url"
            | "original_filename"
            | "original_format"
            | "original_sha256"
            | "assumed_mcje_version_support",
        ) => Text,
        (Kind::Machine, "assumed_min_mcje_version_id") => Version,
        (Kind::Machine, "designers") => Collection(Kind::Designer),
        (Kind::Machine, "movement_modes") => Collection(Kind::Mode),
        (Kind::Machine, "block_palette") => Collection(Kind::Palette),
        (Kind::Designer, "id")
        | (Kind::Mode, "x" | "y" | "z" | "pinhole_size" | "minimal_push_limit")
        | (Kind::Palette, "count") => Integer,
        (Kind::Mode, "cycle_gt") => Cycle,
        (Kind::Mode, "speed") => Number,
        (
            Kind::Designer,
            "dc_username" | "dc_user_id" | "dc_name" | "mc_uuid" | "mc_name" | "youtube_name"
            | "youtube_username",
        )
        | (Kind::Palette, "block") => Text,
        (Kind::Mode, "transformation_mask") => Mask,
        _ => bail!("unknown filter field '{field}'"),
    })
}

fn compile(value: &Value, kind: Kind) -> Result<Expr> {
    let object = value
        .as_object()
        .ok_or_else(|| anyhow!("expected a filter object"))?;
    let mut nodes = Vec::new();
    for (key, value) in object {
        if key == "and" || key == "or" {
            let xs = value
                .as_array()
                .ok_or_else(|| anyhow!("{key} expects a list"))?;
            let xs = xs
                .iter()
                .map(|v| compile(v, kind))
                .collect::<Result<Vec<_>>>()?;
            nodes.push(if key == "and" {
                Expr::And(xs)
            } else {
                Expr::Or(xs)
            });
        } else if key == "not" {
            nodes.push(Expr::Not(Box::new(compile(value, kind)?)));
        } else {
            let key = match (kind, key.as_str()) {
                (Kind::Machine, "authors") => "designers",
                (_, key) => key,
            };
            let ty = field_type(kind, key)?;
            let conditions = value
                .as_object()
                .ok_or_else(|| anyhow!("'{key}' expects a comparison object"))?;
            if let FieldType::Collection(nested) = ty {
                ensure!(
                    !conditions.is_empty(),
                    "'{key}' requires some, none or every"
                );
                for (quantifier, predicate) in conditions {
                    ensure!(
                        ["some", "none", "every"].contains(&quantifier.as_str()),
                        "unknown collection predicate '{quantifier}'"
                    );
                    nodes.push(Expr::Collection(
                        key.to_owned(),
                        quantifier.clone(),
                        Box::new(compile(predicate, nested)?),
                    ));
                }
                continue;
            }
            let mut comparisons = Vec::new();
            for (operator, operand) in conditions {
                let scalar_valid = |v: &Value| match ty {
                    FieldType::Text => v.is_string(),
                    FieldType::Version => v.as_str().and_then(crate::mcje::McjeVersionId::parse).is_some(),
                    FieldType::Integer => v.as_i64().is_some(),
                    FieldType::Number => v.is_number(),
                    FieldType::Cycle => v.as_i64().is_some() || v.as_str().is_some_and(|ticks| {
                        !ticks.is_empty() && ticks.bytes().all(|digit| digit.is_ascii_digit())
                    }),
                    FieldType::Mask => v.as_u64().is_some_and(|n| n <= crate::TRANSFORMATION_BITS),
                    _ => false,
                };
                let valid = match operator.as_str() {
                    "eq" | "ne" => operand.is_null() || scalar_valid(operand),
                    "ne_field" => {
                        matches!(ty, FieldType::Integer | FieldType::Cycle)
                            && operand.as_str().is_some_and(|field| {
                                matches!(field_type(kind, field), Ok(FieldType::Integer | FieldType::Cycle))
                            })
                    }
                    "in" => operand
                        .as_array()
                        .is_some_and(|xs| xs.iter().all(scalar_valid)),
                    "is_null" => operand.is_boolean(),
                    "contains" | "starts_with" => {
                        matches!(ty, FieldType::Text) && operand.is_string()
                    }
                    "lt" | "lte" | "gt" | "gte" => {
                        !matches!(ty, FieldType::Text) && scalar_valid(operand)
                    }
                    "has_all" | "has_any" => matches!(ty, FieldType::Mask) && scalar_valid(operand),
                    _ => false,
                };
                ensure!(valid, "invalid operator or value for '{key}.{operator}'");
                comparisons.push((operator.clone(), operand.clone()));
            }
            nodes.push(Expr::Compare(key.to_owned(), comparisons));
        }
    }
    Ok(Expr::And(nodes))
}

fn compare_integers(a: &Value, b: &Value) -> Option<Ordering> {
    match (a.as_str(), b.as_str()) {
        (Some(a), Some(b)) => {
            let a = a.trim_start_matches('0');
            let b = b.trim_start_matches('0');
            Some(a.len().cmp(&b.len()).then_with(|| a.cmp(b)))
        }
        (Some(_), None) => {
            let b = b.as_i64()?;
            if b < 0 {
                return Some(Ordering::Greater);
            }
            compare_integers(a, &Value::String(b.to_string()))
        }
        (None, Some(_)) => compare_integers(b, a).map(Ordering::reverse),
        (None, None) => Some(a.as_i64()?.cmp(&b.as_i64()?)),
    }
}

fn mode_speed(mode: &Value) -> Option<f64> {
    let cycle = &mode["cycle_gt"];
    let ticks = cycle.as_f64().or_else(|| cycle.as_str()?.parse().ok())?;
    let displacement = [
        mode["x"].as_f64()?,
        mode["y"].as_f64()?,
        mode["z"].as_f64()?,
    ];
    (ticks > 0.0).then(|| blocks_per_second(displacement, ticks))
}

fn evaluate(expr: &Expr, value: &Value) -> bool {
    match expr {
        Expr::And(xs) => xs.iter().all(|x| evaluate(x, value)),
        Expr::Or(xs) => xs.iter().any(|x| evaluate(x, value)),
        Expr::Not(x) => !evaluate(x, value),
        Expr::Collection(field, quantifier, x) => {
            let Some(xs) = value[field].as_array() else {
                return false;
            };
            match quantifier.as_str() {
                "some" => xs.iter().any(|v| evaluate(x, v)),
                "none" => !xs.iter().any(|v| evaluate(x, v)),
                _ => xs.iter().all(|v| evaluate(x, v)),
            }
        }
        Expr::Compare(field, comparisons) => {
            let derived;
            let actual = if field == "speed" {
                derived = serde_json::json!(mode_speed(value));
                &derived
            } else if field == "assumed_mcje_version_support" {
                derived = serde_json::json!(value["assumed_min_mcje_version_id"].as_str()
                    .and_then(crate::mcje::McjeVersionId::parse)
                    .map(|id| format!("{}+", id.release().name)));
                &derived
            } else {
                &value[field]
            };
            let compare = |expected: &Value| {
                if field == "speed" {
                    actual.as_f64()?.partial_cmp(&expected.as_f64()?)
                } else if field == "assumed_min_mcje_version_id" {
                    let a = crate::mcje::McjeVersionId::parse(actual.as_str()?)?;
                    let b = crate::mcje::McjeVersionId::parse(expected.as_str()?)?;
                    Some(a.cmp(&b))
                } else {
                    compare_integers(actual, expected)
                }
            };
            let equals = |expected: &Value| {
                actual == expected
                    || (matches!(field.as_str(), "cycle_gt" | "speed" | "assumed_min_mcje_version_id")
                        && compare(expected) == Some(Ordering::Equal))
            };
            comparisons.iter().all(|(op, operand)| {
                match op.as_str() {
                    "eq" => equals(operand),
                    "ne" => !equals(operand),
                    "ne_field" => operand.as_str().is_some_and(|other| {
                        compare_integers(actual, &value[other]).is_some_and(|order| order.is_ne())
                    }),
                    "in" => operand.as_array().is_some_and(|xs| xs.iter().any(equals)),
                    "is_null" => actual.is_null() == operand.as_bool().unwrap_or(false),
                    "contains" => actual
                        .as_str()
                        .zip(operand.as_str())
                        .is_some_and(|(a, b)| a.contains(b)),
                    "starts_with" => actual
                        .as_str()
                        .zip(operand.as_str())
                        .is_some_and(|(a, b)| a.starts_with(b)),
                    "has_all" => actual
                        .as_u64()
                        .zip(operand.as_u64())
                        .is_some_and(|(a, b)| a & b == b),
                    "has_any" => actual
                        .as_u64()
                        .zip(operand.as_u64())
                        .is_some_and(|(a, b)| a & b != 0),
                    "lt" | "lte" | "gt" | "gte" => compare(operand)
                        .is_some_and(|order| match op.as_str() {
                            "lt" => order.is_lt(),
                            "lte" => order.is_le(),
                            "gt" => order.is_gt(),
                            _ => order.is_ge(),
                        }),
                    _ => false,
                }
            })
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn validates_nested_types_and_large_masks() {
        let filter = MachineFilter::parse("{ movement_modes: { some: { cycle_gt: { lte: 18 }, transformation_mask: { has_all: 140737488355328 } } } }").unwrap();
        let value = serde_json::json!({"movement_modes":[{"cycle_gt":16,"transformation_mask":140737488355329_u64}]});
        assert!(evaluate(&filter.0, &value));
        assert!(MachineFilter::parse("{ block_count: { contains: \"x\" } }").is_err());
        assert!(MachineFilter::parse("{ mystery: { eq: 1 } }").is_err());
        assert!(
            MachineFilter::parse("{ movement_modes: { some: { x: { eq: \"east\" } } } }").is_err()
        );
        assert!(MachineFilter::parse("{ id: { eq: $id } }").is_err());
    }
    #[test]
    fn boolean_and_empty_collection_semantics() {
        let f = MachineFilter::parse("{ or: [{name: {contains: \"slime\"}}, {designers: {none: {dc_username: {eq: \"a\"}}}}] }").unwrap();
        assert!(evaluate(
            &f.0,
            &serde_json::json!({"name":"engine","designers":[]})
        ));
        assert!(!evaluate(
            &f.0,
            &serde_json::json!({"name":"engine","designers":[{"dc_username":"a"}]})
        ));
    }

    #[test]
    fn integer_fields_can_be_compared_for_inequality() {
        let filter =
            MachineFilter::parse(r#"{ movement_mode_count: { ne_field: "direction_count" } }"#)
                .unwrap();
        for (modes, directions, expected) in [(2, 1, true), (1, 2, true), (2, 2, false)] {
            let value =
                serde_json::json!({"movement_mode_count": modes, "direction_count": directions});
            assert_eq!(evaluate(&filter.0, &value), expected);
        }
        assert!(!evaluate(
            &filter.0,
            &serde_json::json!({"movement_mode_count": 2})
        ));
        assert!(MachineFilter::parse(r#"{ movement_mode_count: { ne_field: "name" } }"#).is_err());
    }
}
