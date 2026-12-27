pub use crate::limits::MAX_BLOCKS;
use anyhow::{anyhow, bail, ensure, Context, Result};
use fmdb_core::{AssumedMcjeVersionSupport, Block, PaletteEntry, Pos};
use nucleation::{
    blockpedia,
    formats::{limits::DecodeLimits, manager::get_manager},
    BlockState, UniversalSchematic,
};
use std::collections::BTreeMap;

const MAX_HORIZONTAL_AXIS: usize = 1024;
const MAX_HEIGHT: usize = 256;
pub(crate) const MAX_VOLUME: usize = 4 * 1024 * 1024;
pub(crate) const MAX_ARCHIVE_VOLUME: usize = 8 * 1024 * 1024;
const MAX_ARCHIVE_BLOCKS: usize = 1 << 19;

pub fn decode(bytes: &[u8]) -> Result<(String, UniversalSchematic)> {
    decode_with_volume(bytes, MAX_VOLUME)
}

pub(crate) fn decode_archive(bytes: &[u8]) -> Result<(String, UniversalSchematic)> {
    decode_with_volume(bytes, MAX_ARCHIVE_VOLUME)
}

fn decode_with_volume(bytes: &[u8], max_volume: usize) -> Result<(String, UniversalSchematic)> {
    let limits = DecodeLimits {
        max_input_bytes: 16 * 1024 * 1024,
        max_decompressed_bytes: 64 * 1024 * 1024,
        max_dimension: MAX_HORIZONTAL_AXIS,
        max_volume,
        max_regions: 128,
        max_palette_entries: 16384,
        max_entities: 4096,
        max_block_entities: 16384,
        max_nbt_collection_items: max_volume,
        max_nbt_nodes: 4 * 1024 * 1024,
        ..DecodeLimits::default()
    };
    let manager = get_manager();
    let mut result = manager
        .lock()
        .map_err(|_| anyhow!("format manager lock poisoned"))?
        .read_bounded_with_format(bytes, &limits)
        .context("decode schematic")?;
    ensure!(
        ["litematic", "schematic", "classic_schematic"].contains(&result.0.as_str()),
        "unsupported input format {}",
        result.0
    );
    if result.0 == "classic_schematic" {
        result.1 = decode_classic_exact(bytes, &limits)?;
    }
    Ok(result)
}

/// The pinned classic importer uses a small legacy-name table with stone
/// fallbacks (including observer/slime IDs). Use Nucleation's complete vanilla
/// flattening tables instead, after bounded validation of the original input.
fn decode_classic_exact(bytes: &[u8], limits: &DecodeLimits) -> Result<UniversalSchematic> {
    use nucleation::nbt::{io::read_nbt_with_limits, Endian, NbtValue};
    use std::io::Read;
    let mut raw = Vec::new();
    flate2::read::GzDecoder::new(bytes)
        .take(limits.max_decompressed_bytes as u64 + 1)
        .read_to_end(&mut raw)?;
    ensure!(
        raw.len() <= limits.max_decompressed_bytes,
        "decompressed legacy input exceeds limit"
    );
    let NbtValue::Compound(root) =
        read_nbt_with_limits(&mut std::io::Cursor::new(raw), Endian::Big, limits.nbt())?
    else {
        bail!("legacy root is not a compound");
    };
    for key in ["TileEntities"] {
        if let Some(NbtValue::List(xs)) = root.get(key) {
            ensure!(xs.is_empty(), "legacy {key} are unsupported");
        }
    }
    let dimension = |key: &str| -> Result<i32> {
        match root.get(key) {
            Some(NbtValue::Short(v)) => Ok(*v as i32),
            Some(NbtValue::Int(v)) => Ok(*v),
            _ => bail!("missing legacy dimension {key}"),
        }
    };
    let (width, height, length) = (
        dimension("Width")?,
        dimension("Height")?,
        dimension("Length")?,
    );
    let volume = limits.check_dimensions((width as i64, height as i64, length as i64))?;
    let Some(NbtValue::ByteArray(ids)) = root.get("Blocks") else {
        bail!("missing legacy Blocks");
    };
    let Some(NbtValue::ByteArray(data)) = root.get("Data") else {
        bail!("missing legacy Data");
    };
    ensure!(
        ids.len() == volume && data.len() == volume,
        "legacy block array length mismatch"
    );
    let add = match root.get("AddBlocks") {
        Some(NbtValue::ByteArray(xs)) => Some(xs),
        _ => None,
    };
    if let Some(add) = add {
        ensure!(
            add.len() == volume.div_ceil(2),
            "legacy AddBlocks length mismatch"
        );
    }
    let mut output = UniversalSchematic::new("Legacy schematic".into());
    if let Some(NbtValue::List(entities)) = root.get("Entities") {
        for entity in entities {
            let NbtValue::Compound(nbt) = entity else {
                bail!("invalid legacy entity");
            };
            let entity =
                nucleation::Entity::from_nbt(&nbt.to_quartz_nbt()).map_err(|e| anyhow!(e))?;
            output.add_entity(entity);
        }
    }
    for index in 0..volume {
        let high = add
            .map(|xs| {
                let v = xs[index / 2] as u8;
                if index % 2 == 0 {
                    v & 15
                } else {
                    v >> 4
                }
            })
            .unwrap_or(0);
        let id = ids[index] as u8 as u16 | (high as u16) << 8;
        if id == 0 {
            continue;
        }
        let packed = (id as i32) << 4 | (data[index] as u8 & 15) as i32;
        let state = nucleation::dataconverter::flattening::get_nbt_for_id(packed);
        let state = BlockState::from_nbt(&state.to_quartz_nbt()).map_err(|e| anyhow!(e))?;
        ensure!(
            state.name != "minecraft:air",
            "unknown legacy block ID {id} (metadata {})",
            data[index]
        );
        let x = (index % width as usize) as i32;
        let z = (index / width as usize % length as usize) as i32;
        let y = (index / (width * length) as usize) as i32;
        output.set_block(x, y, z, &state);
    }
    // The flattening table emits 1.13 states; upgrade the remaining chain once.
    output.metadata.mc_version = Some(1451);
    output.metadata.source_data_version = Some(1451);
    Ok(output)
}

/// Extract occupied global cells before merging. Conflicting regions are an
/// input error even when passive-material replacement would hide the conflict.
pub fn extract(schematic: &UniversalSchematic) -> Result<Vec<Block>> {
    extract_with_limit(schematic, MAX_BLOCKS)
}

pub(crate) fn extract_archive(schematic: &UniversalSchematic) -> Result<Vec<Block>> {
    extract_with_limit(schematic, MAX_ARCHIVE_BLOCKS)
}

fn extract_with_limit(schematic: &UniversalSchematic, max_blocks: usize) -> Result<Vec<Block>> {
    let mut cells = BTreeMap::<Pos, Block>::new();
    for region in schematic.get_all_regions().values() {
        ensure!(
            region.block_entities.is_empty(),
            "block entity data is not supported by the simulator"
        );
        let palette = region.get_palette();
        for ((x, y, z), index) in region.content_cells() {
            let state = palette
                .get(index as usize)
                .ok_or_else(|| anyhow!("invalid palette index"))?;
            if ["minecraft:air", "minecraft:cave_air", "minecraft:void_air"]
                .contains(&state.name.as_str())
            {
                continue;
            }
            let block = Block {
                pos: Pos::new(x, y, z),
                name: state.name.to_string(),
                properties: state
                    .properties
                    .iter()
                    .map(|(k, v)| (k.to_string(), v.to_string()))
                    .collect(),
            };
            if let Some(previous) = cells.insert(block.pos, block.clone()) {
                ensure!(
                    previous == block,
                    "conflicting occupied regions at {x},{y},{z}"
                );
            }
            ensure!(
                cells.len() <= max_blocks,
                "occupied block limit exceeded ({max_blocks})"
            );
        }
    }
    ensure!(!cells.is_empty(), "schematic is empty");
    Ok(cells.into_values().collect())
}

pub(crate) fn is_glazed_terracotta(name: &str) -> bool {
    name.starts_with("minecraft:")
        && name.ends_with("_glazed_terracotta")
        && blockpedia::get_block(name).is_some()
}

pub(crate) fn is_glass_pane(name: &str) -> bool {
    name == "minecraft:glass_pane"
        || (name.starts_with("minecraft:")
            && name.ends_with("_stained_glass_pane")
            && blockpedia::get_block(name).is_some())
}

pub(crate) fn assumed_mcje_version_support(blocks: &[Block]) -> AssumedMcjeVersionSupport {
    use AssumedMcjeVersionSupport::*;
    blocks
        .iter()
        .map(|block| match block.name.as_str() {
            "minecraft:redstone_block" => V1_5,
            "minecraft:slime_block" => V1_8,
            "minecraft:observer" => V1_11,
            name if is_glazed_terracotta(name) => V1_12,
            "minecraft:note_block" => V1_13,
            "minecraft:honey_block" => V1_15,
            _ => Beta1_7,
        })
        .max()
        .unwrap_or_default()
}

pub fn normalize(mut block: Block) -> Result<Block> {
    let short = block
        .name
        .strip_prefix("minecraft:")
        .ok_or_else(|| anyhow!("non-vanilla block {}", block.name))?
        .to_owned();
    ensure!(
        block.properties.get("waterlogged").map(String::as_str) != Some("true"),
        "waterlogged block {}",
        block.name
    );
    if [
        "water",
        "lava",
        "red_sand",
        "gravel",
        "suspicious_sand",
        "suspicious_gravel",
        "dragon_egg",
        "scaffolding",
    ]
    .contains(&short.as_str())
        || short.ends_with("_concrete_powder")
    {
        bail!("unsupported fluid or falling block {}", block.name);
    }
    if short.ends_with("trapdoor") {
        block.name = "minecraft:iron_trapdoor".into();
        block
            .properties
            .retain(|k, _| ["facing", "half", "open", "powered"].contains(&k.as_str()));
    } else if short.ends_with("fence_gate") {
        block.name = "minecraft:oak_fence_gate".into();
    } else if is_glass_pane(&block.name) {
        // Panes use boolean connections. Let the wall defaults fill in missing sides and the post.
        block.properties.remove("waterlogged");
        for (side, value) in &mut block.properties {
            *value = match value.as_str() {
                "true" => "low",
                "false" => "none",
                _ => bail!("invalid state {}[{side}={value}]", block.name),
            }
            .into();
        }
        block.name = "minecraft:cobblestone_wall".into();
    } else if is_glazed_terracotta(&block.name) {
        block.name = "minecraft:orange_glazed_terracotta".into();
    } else if [
        "hardened_clay",
        "stained_hardened_clay",
        "stained_harden_clay",
    ]
    .contains(&short.as_str())
    {
        // Legacy names for ordinary terracotta have the same inert-solid behavior.
        block.name = "minecraft:cobblestone".into();
        block.properties.clear();
    } else if ![
        "piston",
        "sticky_piston",
        "piston_head",
        "observer",
        "slime_block",
        "honey_block",
        "tnt",
        "sand",
        "anvil",
        "chipped_anvil",
        "damaged_anvil",
        "redstone_block",
        "rail",
        "powered_rail",
        "detector_rail",
        "activator_rail",
        "redstone_lamp",
        "note_block",
        "obsidian",
        "bedrock",
        "barrier",
    ]
    .contains(&short.as_str())
    {
        let facts = blockpedia::get_block(&block.name)
            .ok_or_else(|| anyhow!("unknown vanilla block {}", block.name))?;
        // A full cube can still be an active mechanism. Only inert material
        // kinds may be abstracted as cobblestone or glass.
        ensure!(
            !facts.has_block_entity
                && [
                    "minecraft:block",
                    "minecraft:rotated_pillar",
                    "minecraft:stair",
                    "minecraft:slab",
                    "minecraft:fence",
                    "minecraft:wall",
                    "minecraft:transparent",
                    "minecraft:stained_glass",
                    "minecraft:tinted_glass",
                    "minecraft:colored_falling",
                    "minecraft:infested",
                    "minecraft:half_transparent"
                ]
                .contains(&facts.kind),
            "unsupported functional block {} (kind {})",
            block.name,
            facts.kind
        );
        if facts.kind == "minecraft:wall" {
            // Minecarts collide with the post and connected sides above the wall.
            block.name = "minecraft:cobblestone_wall".into();
        } else {
            block.name = if facts.transparent || !facts.full_cube {
                "minecraft:glass"
            } else {
                "minecraft:cobblestone"
            }
            .into();
            block.properties.clear();
        }
    }
    if let Some(facts) = blockpedia::get_block(&block.name) {
        let source = block.properties.clone();
        block.properties = facts
            .default_state
            .iter()
            .map(|(k, v)| (k.to_string(), v.to_string()))
            .collect();
        for (key, value) in source {
            if key == "waterlogged" {
                continue;
            }
            let allowed = facts.properties.iter().find(|(k, _)| *k == key);
            if let Some((_, values)) = allowed {
                ensure!(
                    values.contains(&value.as_str()),
                    "invalid state {}[{key}={value}]",
                    block.name
                );
                block.properties.insert(key, value);
            } else {
                bail!("unsupported property {}[{key}={value}]", block.name);
            }
        }
        block.properties.remove("waterlogged");
    }
    Ok(block)
}

pub fn normalized_blocks(schematic: &UniversalSchematic) -> Result<Vec<Block>> {
    normalize_blocks(extract_archive(schematic)?)
}

pub(crate) fn normalize_blocks(blocks: Vec<Block>) -> Result<Vec<Block>> {
    let mut blocks = blocks
        .into_iter()
        .map(normalize)
        .collect::<Result<Vec<_>>>()?;
    rebase(&mut blocks)?;
    validate_piston_heads(&blocks)?;
    Ok(blocks)
}

fn validate_piston_heads(blocks: &[Block]) -> Result<()> {
    use fmdb_core::transform::direction;
    let by_pos: BTreeMap<_, _> = blocks.iter().map(|b| (b.pos, b)).collect();
    for b in blocks {
        if b.name == "minecraft:piston_head" {
            let facing = b
                .properties
                .get("facing")
                .context("piston head has no facing")?;
            let d = direction(facing)?;
            let behind = Pos::new(b.pos.x - d.x, b.pos.y - d.y, b.pos.z - d.z);
            let piston = by_pos.get(&behind).context("orphan piston head")?;
            let sticky = b.properties.get("type").is_some_and(|v| v == "sticky");
            ensure!(
                piston.name
                    == if sticky {
                        "minecraft:sticky_piston"
                    } else {
                        "minecraft:piston"
                    }
                    && piston.properties.get("facing") == Some(facing)
                    && piston
                        .properties
                        .get("extended")
                        .is_some_and(|v| v == "true"),
                "mismatched piston head"
            );
        } else if ["minecraft:piston", "minecraft:sticky_piston"].contains(&b.name.as_str())
            && b.properties.get("extended").is_some_and(|v| v == "true")
        {
            let d = direction(b.properties.get("facing").context("piston has no facing")?)?;
            let front = Pos::new(b.pos.x + d.x, b.pos.y + d.y, b.pos.z + d.z);
            ensure!(
                by_pos
                    .get(&front)
                    .is_some_and(|head| head.name == "minecraft:piston_head"),
                "extended piston is missing its head"
            );
        }
    }
    Ok(())
}

pub(crate) fn occupied_bounds(blocks: &[Block]) -> Result<(Pos, [u64; 3])> {
    let (first, rest) = blocks.split_first().context("empty machine")?;
    let mut min = first.pos.components();
    let mut max = min;
    for block in rest {
        for (axis, coordinate) in block.pos.components().into_iter().enumerate() {
            min[axis] = min[axis].min(coordinate);
            max[axis] = max[axis].max(coordinate);
        }
    }
    let dimensions = std::array::from_fn(|axis| u64::from(max[axis].abs_diff(min[axis])) + 1);
    Ok((Pos::new(min[0], min[1], min[2]), dimensions))
}

pub fn rebase(blocks: &mut [Block]) -> Result<[u32; 3]> {
    let (min, dimensions) = occupied_bounds(blocks)?;
    let [width, height, length] = dimensions;
    ensure!(
        width.max(length) <= MAX_HORIZONTAL_AXIS as u64,
        "machine exceeds maximum occupied horizontal axis length {MAX_HORIZONTAL_AXIS}"
    );
    ensure!(
        height <= MAX_HEIGHT as u64,
        "machine exceeds maximum occupied height {MAX_HEIGHT}"
    );
    for b in blocks.iter_mut() {
        b.pos = Pos::new(b.pos.x - min.x, b.pos.y - min.y, b.pos.z - min.z);
    }
    blocks.sort_by_key(|b| (b.pos.y, b.pos.z, b.pos.x));
    Ok(dimensions.map(|v| v as u32))
}

pub fn to_schematic(blocks: &[Block], name: &str) -> UniversalSchematic {
    let mut output = UniversalSchematic::new(name.to_owned());
    output.metadata.created = Some(0);
    output.metadata.modified = Some(0);
    for block in blocks {
        let mut state = BlockState::new(block.name.clone());
        for (k, v) in &block.properties {
            state.set_property(k.clone(), v.clone());
        }
        output.set_block(block.pos.x, block.pos.y, block.pos.z, &state);
    }
    output.metadata.mc_version = Some(nucleation::dataconverter::CANONICAL_DATA_VERSION);
    output.metadata.source_data_version = output.metadata.mc_version;
    output
}

pub fn palette(blocks: &[Block]) -> Vec<PaletteEntry> {
    let mut counts = BTreeMap::<String, u32>::new();
    for b in blocks {
        *counts.entry(b.name.clone()).or_default() += 1;
    }
    counts
        .into_iter()
        .map(|(block, count)| PaletteEntry { block, count })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn version_support_uses_the_last_matching_rule() {
        let mut blocks = Vec::new();
        for (name, expected) in [
            ("piston", "Beta 1.7+"),
            ("redstone_block", "1.5+"),
            ("slime_block", "1.8+"),
            ("cobblestone_wall", "1.8+"),
            ("observer", "1.11+"),
            ("terracotta", "1.11+"),
            ("red_terracotta", "1.11+"),
            ("stained_hardened_clay", "1.11+"),
            ("red_glazed_terracotta", "1.12+"),
            ("note_block", "1.13+"),
            ("honey_block", "1.15+"),
        ] {
            blocks.insert(
                0,
                Block {
                    pos: Pos::default(),
                    name: format!("minecraft:{name}"),
                    properties: Default::default(),
                },
            );
            let version = assumed_mcje_version_support(&blocks);
            assert_eq!(version.as_str(), expected);
            assert_eq!(serde_json::to_value(version).unwrap(), expected);
        }
    }
}
