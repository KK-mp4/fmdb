use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, HashSet};

pub const CATALOG_VERSION: u32 = 4;
pub const TRANSFORMATION_BITS: u64 = (1_u64 << 48) - 1;
pub const VIEWER_MC_VERSION: &str = "1.20.4";
pub const VIEWER_DATA_VERSION: i32 = 3700;

#[derive(
    Debug, Clone, Copy, Default, Serialize, Deserialize, PartialEq, Eq, PartialOrd, Ord, Hash,
)]
pub struct Pos {
    pub x: i32,
    pub y: i32,
    pub z: i32,
}

impl Pos {
    pub const fn new(x: i32, y: i32, z: i32) -> Self {
        Self { x, y, z }
    }
    pub fn components(self) -> [i32; 3] {
        [self.x, self.y, self.z]
    }
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct Block {
    pub pos: Pos,
    pub name: String,
    #[serde(default)]
    pub properties: BTreeMap<String, String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct MovementMode {
    pub x: i32,
    pub y: i32,
    pub z: i32,
    pub cycle_gt: CycleTicks,
    pub transformation_mask: u64,
    #[serde(default)]
    pub pinhole_size: Option<u32>,
    #[serde(default)]
    pub minimal_push_limit: Option<u32>,
}

/// Simulated periods stay JSON numbers. Longer, manually measured periods use
/// decimal strings so SQLite and JavaScript can preserve every digit.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq, Hash)]
#[serde(untagged)]
pub enum CycleTicks {
    Simulated(u32),
    #[serde(deserialize_with = "deserialize_long_cycle")]
    Long(String),
}

fn deserialize_long_cycle<'de, D: serde::Deserializer<'de>>(d: D) -> Result<String, D::Error> {
    let ticks = String::deserialize(d)?;
    if ticks.len() <= 300
        && !ticks.starts_with('0')
        && ticks.bytes().all(|digit| digit.is_ascii_digit())
        && !ticks.is_empty()
        && ticks.parse::<u32>().is_err()
    {
        Ok(ticks)
    } else {
        Err(serde::de::Error::custom("expected a decimal cycle exceeding u32 (at most 300 digits)"))
    }
}

impl From<u32> for CycleTicks {
    fn from(ticks: u32) -> Self {
        Self::Simulated(ticks)
    }
}

impl CycleTicks {
    pub fn as_u32(&self) -> Option<u32> {
        match self {
            Self::Simulated(ticks) => Some(*ticks),
            Self::Long(_) => None,
        }
    }

    fn as_f64(&self) -> f64 {
        match self {
            Self::Simulated(ticks) => f64::from(*ticks),
            Self::Long(ticks) => ticks.parse().expect("validated decimal cycle"),
        }
    }
}

pub fn minimal_push_limit(modes: &[MovementMode]) -> Option<u32> {
    let mut limit = modes.first()?.minimal_push_limit?;
    for mode in &modes[1..] {
        limit = limit.max(mode.minimal_push_limit?);
    }
    Some(limit)
}

fn gcd(mut a: u32, mut b: u32) -> u32 {
    while b != 0 {
        (a, b) = (b, a % b);
    }
    a
}

pub fn direction_count(modes: &[MovementMode]) -> usize {
    modes
        .iter()
        .filter_map(|mode| {
            let vector = [mode.x, mode.y, mode.z];
            let divisor = vector.map(i32::unsigned_abs).into_iter().fold(0, gcd);
            (divisor != 0)
                .then(|| vector.map(|component| i64::from(component) / i64::from(divisor)))
        })
        .collect::<HashSet<_>>()
        .len()
}

pub fn movement_mode_count(modes: &[MovementMode]) -> usize {
    modes
        .iter()
        .map(|mode| (mode.x, mode.y, mode.z, &mode.cycle_gt))
        .collect::<HashSet<_>>()
        .len()
}

pub fn machine_name(modes: &[MovementMode]) -> String {
    let directionality = match direction_count(modes) {
        0 => return "Unknown movement".into(),
        1 => "Unidirectional".into(),
        2 => "Bidirectional".into(),
        3 => "Tridirectional".into(),
        4 => "Quadridirectional".into(),
        5 => "Pentadirectional".into(),
        6 => "Hexadirectional".into(),
        n => format!("{n}-directional"),
    };
    let horizontal = modes.iter().any(|m| m.x != 0 || m.z != 0);
    let vertical = modes.iter().any(|m| m.y != 0);
    let orientation = match (horizontal, vertical) {
        (true, true) => "Horizontal and Vertical",
        (false, true) => "Vertical",
        _ => "Horizontal",
    };
    let diagonal = modes
        .iter()
        .any(|m| [m.x, m.y, m.z].iter().filter(|&&v| v != 0).count() > 1);
    let speed = modes
        .iter()
        .map(|m| {
            20.0 * (i64::from(m.x).abs() + i64::from(m.y).abs() + i64::from(m.z).abs()) as f64
                / m.cycle_gt.as_f64()
        })
        .fold(0.0, f64::max);
    let fixed = format!("{speed:.3}");
    let formatted = if speed > 0.0 && fixed == "0.000" {
        format!("{speed:.3e}")
    } else {
        fixed.trim_end_matches('0').trim_end_matches('.').to_owned()
    };
    format!(
        "{}{directionality} {orientation} {formatted} blocks/s",
        if diagonal { "Diagonal " } else { "" }
    )
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct PaletteEntry {
    pub block: String,
    pub count: u32,
}

#[derive(Debug, Clone, Copy, Default, Serialize, Deserialize, PartialEq, Eq, PartialOrd, Ord)]
pub enum AssumedMcjeVersionSupport {
    #[default]
    #[serde(rename = "Beta 1.7+")]
    Beta1_7,
    #[serde(rename = "1.5+")]
    V1_5,
    #[serde(rename = "1.8+")]
    V1_8,
    #[serde(rename = "1.11+")]
    V1_11,
    #[serde(rename = "1.12+")]
    V1_12,
    #[serde(rename = "1.13+")]
    V1_13,
    #[serde(rename = "1.15+")]
    V1_15,
}

impl AssumedMcjeVersionSupport {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Beta1_7 => "Beta 1.7+",
            Self::V1_5 => "1.5+",
            Self::V1_8 => "1.8+",
            Self::V1_11 => "1.11+",
            Self::V1_12 => "1.12+",
            Self::V1_13 => "1.13+",
            Self::V1_15 => "1.15+",
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct Designer {
    pub id: i64,
    pub dc_username: Option<String>,
    pub dc_user_id: Option<String>,
    pub dc_name: Option<String>,
    pub mc_uuid: Option<String>,
    pub mc_name: Option<String>,
    pub youtube_name: Option<String>,
    pub youtube_username: Option<String>,
    pub avatar_url: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct ExportCapability {
    pub mc_version: String,
    pub data_version: i32,
    pub format: String,
    pub url: String,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct Machine {
    pub id: i64,
    pub name: String,
    pub original_filename: String,
    pub original_format: String,
    pub original_sha256: String,
    pub source_data_version: Option<i32>,
    #[serde(default)]
    pub assumed_mcje_version_support: Option<AssumedMcjeVersionSupport>,
    pub creation_date: Option<i64>,
    pub source_url: Option<String>,
    #[serde(alias = "authors")]
    pub designers: Vec<Designer>,
    pub size_x: u32,
    pub size_y: u32,
    pub size_z: u32,
    pub block_count: u32,
    #[serde(default)]
    pub minimal_push_limit: Option<u32>,
    pub block_palette: Vec<PaletteEntry>,
    pub movement_modes: Vec<MovementMode>,
    #[serde(default)]
    pub direction_count: usize,
    #[serde(default)]
    pub movement_mode_count: usize,
    pub thumbnail_url: String,
    pub viewer_url: String,
    pub original_url: String,
    pub exports: Vec<ExportCapability>,
    /// For each stat of `Catalog::stats` (by id), the labels of the engines that confirm this machine's value; the other
    /// engines of that stat failed to.
    #[serde(default)]
    pub verified: BTreeMap<String, Vec<String>>,
    /// What each engine (by label, every engine of `Catalog::stats`) found for this machine: the moving cycles it measured
    /// and why some activations failed. The upstream simulator's entry is the stored modes themselves.
    #[serde(default)]
    pub engine_results: BTreeMap<String, EngineResult>,
    /// Serialized flat (`is_active`, ...) so filters and the web see them as plain machine fields.
    #[serde(default, flatten)]
    pub behavior: Behavior,
}

/// Properties found by simulating the machine with extra blocks or by analysing its blocks. `None` means undecided.
#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
pub struct Behavior {
    /// Resumes flying after being stopped by a wall that is then removed.
    pub is_active: Option<bool>,
    /// No lightning-lit fire or snow can disturb the machine while it flies.
    pub is_lightning_proof: Option<bool>,
    /// Flies back the way it came after hitting an immovable wall, without outside help.
    pub is_self_returning: Option<bool>,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct Catalog {
    pub schema_version: u32,
    pub machines: Vec<Machine>,
    #[serde(default)]
    pub designers: Vec<Designer>,
    /// The stats that are verified, in display order.
    #[serde(default)]
    pub stats: Vec<StatInfo>,
}

/// What one engine measured for a machine.
#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
pub struct EngineResult {
    /// Hash of the engine's code when this was measured (`Engine::revision`); a result is reused only while it matches.
    #[serde(default)]
    pub revision: String,
    /// Every moving cycle the engine found, in the order of its shift and period.
    pub modes: Vec<EngineMode>,
    /// Why activations failed to produce a result (one entry per distinct message): an unsupported block, an
    /// out-of-scope event, a spent tick budget. Empty when every activation ran to a result.
    pub errors: Vec<String>,
}

/// One moving cycle measured by an engine.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct EngineMode {
    pub x: i32,
    pub y: i32,
    pub z: i32,
    pub cycle_gt: u32,
    pub minimal_push_limit: u32,
    pub pinhole_size: u32,
}

/// A verified stat and the engines that compute it: every engine for a cross-engine stat, one for a static stat.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct StatInfo {
    pub id: String,
    pub label: String,
    pub engines: Vec<String>,
}

impl Default for Catalog {
    fn default() -> Self {
        Self {
            schema_version: CATALOG_VERSION,
            machines: Vec::new(),
            designers: Vec::new(),
            stats: Vec::new(),
        }
    }
}

#[cfg(test)]
mod name_tests {
    use super::*;
    fn mode(x: i32, y: i32, z: i32, cycle_gt: u32) -> MovementMode {
        MovementMode {
            x,
            y,
            z,
            cycle_gt: cycle_gt.into(),
            transformation_mask: 1,
            pinhole_size: None,
            minimal_push_limit: None,
        }
    }
    #[test]
    fn names_use_manhattan_speed_and_diagonal_modes() {
        assert_eq!(
            machine_name(&[mode(-1, 0, -1, 10)]),
            "Diagonal Unidirectional Horizontal 4 blocks/s"
        );
        assert_eq!(
            machine_name(&[mode(1, 0, 0, 10), mode(-1, 0, 0, 12)]),
            "Bidirectional Horizontal 2 blocks/s"
        );
        assert_eq!(
            machine_name(&[mode(0, 1, 0, 12)]),
            "Unidirectional Vertical 1.667 blocks/s"
        );
        assert_eq!(
            machine_name(&[mode(1, 0, 0, 10), mode(0, 1, 0, 10)]),
            "Bidirectional Horizontal and Vertical 2 blocks/s"
        );
    }

    #[test]
    fn modes_with_the_same_heading_share_a_direction() {
        let modes = [mode(0, 0, -1, 13), mode(0, 0, -1, 15)];
        assert_eq!(direction_count(&modes), 1);
        assert_eq!(movement_mode_count(&modes), 2);
        assert_eq!(
            machine_name(&modes),
            "Unidirectional Horizontal 1.538 blocks/s"
        );
    }

    #[test]
    fn directions_preserve_sign_and_component_ratios() {
        let modes = [
            mode(1, -2, 0, 10),
            mode(2, -4, 0, 10),
            mode(-1, 2, 0, 10),
            mode(1, -1, 0, 10),
            mode(1, -2, 0, 10),
        ];
        assert_eq!(direction_count(&modes), 3);
        assert_eq!(movement_mode_count(&modes), 4);
    }
}
