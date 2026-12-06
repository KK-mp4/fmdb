use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;

pub const CATALOG_VERSION: u32 = 1;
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
    pub cycle_gt: u32,
    pub transformation_mask: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct PaletteEntry {
    pub block: String,
    pub count: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct Author {
    pub id: i64,
    pub dc_username: String,
    pub dc_name: Option<String>,
    pub mc_uuid: Option<String>,
    pub mc_name: Option<String>,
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
    pub creation_date: Option<i64>,
    pub source_url: Option<String>,
    pub authors: Vec<Author>,
    pub size_x: u32,
    pub size_y: u32,
    pub size_z: u32,
    pub block_count: u32,
    pub block_palette: Vec<PaletteEntry>,
    pub movement_modes: Vec<MovementMode>,
    pub thumbnail_url: String,
    pub viewer_url: String,
    pub original_url: String,
    pub exports: Vec<ExportCapability>,
    pub simulation_version: String,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct Catalog {
    pub schema_version: u32,
    pub machines: Vec<Machine>,
}

impl Default for Catalog {
    fn default() -> Self {
        Self {
            schema_version: CATALOG_VERSION,
            machines: Vec::new(),
        }
    }
}
