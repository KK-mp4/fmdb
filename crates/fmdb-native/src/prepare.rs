use crate::{export::verified_export, import::Metadata, schematic, simulation, stats};
use anyhow::{ensure, Context, Result};
use fmdb_core::{AssumedMcjeVersionSupport, Block, MovementMode, PaletteEntry};
use nucleation::{formats::snapshot::to_snapshot, UniversalSchematic};
use std::path::Path;

pub struct Prepared {
    pub original: Vec<u8>,
    pub original_filename: String,
    pub original_format: String,
    pub original_sha256: String,
    pub source_data_version: Option<i32>,
    pub assumed_mcje_version_support: AssumedMcjeVersionSupport,
    pub name: String,
    pub metadata: Metadata,
    pub source_path: String,
    pub blocks: Vec<Block>,
    pub dimensions: [u32; 3],
    pub palette: Vec<PaletteEntry>,
    pub modes: Vec<MovementMode>,
    /// For each stat (by id), the engines that confirm it, see `stats`.
    pub verified: std::collections::BTreeMap<String, Vec<String>>,
    /// What each engine (by label) measured, with the errors of its failed activations, see `stats`.
    pub engine_results: std::collections::BTreeMap<String, fmdb_core::EngineResult>,
    pub ir: Vec<u8>,
    pub schematic: UniversalSchematic,
    pub viewer: Vec<u8>,
}

pub(crate) fn prepare_machine(
    path: &Path,
    source_path: String,
    original: Vec<u8>,
    original_sha256: String,
    metadata: Metadata,
    max_ticks: u32,
    cached_engines: &std::collections::BTreeMap<String, fmdb_core::EngineResult>,
) -> Result<Prepared> {
    let original_filename = path
        .file_name()
        .and_then(|s| s.to_str())
        .context("input filename must be UTF-8")?
        .to_owned();
    let original_format = path
        .extension()
        .and_then(|x| x.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    let (detected, mut input) = schematic::decode(&original)?;
    let source_data_version = if detected == "classic_schematic" {
        None
    } else {
        input
            .metadata
            .source_data_version
            .or(input.metadata.mc_version)
    };
    input.convert_to_canonical();
    let source_blocks = schematic::extract(&input)?;
    let assumed_mcje_version_support = schematic::assumed_mcje_version_support(&source_blocks);
    let mut entities = crate::entities::extract(&input)?;
    let engine = crate::engine::Engine::for_machine(
        assumed_mcje_version_support,
        &source_blocks,
        !entities.is_empty(),
    );
    let origin = fmdb_core::Pos::new(
        source_blocks.iter().map(|b| b.pos.x).min().unwrap(),
        source_blocks.iter().map(|b| b.pos.y).min().unwrap(),
        source_blocks.iter().map(|b| b.pos.z).min().unwrap(),
    );
    for entity in &mut entities {
        entity.position.0 -= f64::from(origin.x);
        entity.position.1 -= f64::from(origin.y);
        entity.position.2 -= f64::from(origin.z);
    }
    let mut blocks = schematic::normalize_blocks(source_blocks).with_context(|| {
        format!(
            "normalize source with assumed MCJE version support {}",
            assumed_mcje_version_support.as_str()
        )
    })?;
    let dimensions = schematic::rebase(&mut blocks)?;
    let volume = dimensions.into_iter().map(u64::from).product::<u64>();
    ensure!(
        volume <= schematic::MAX_VOLUME as u64,
        "machine bounding volume exceeds the export volume limit ({})",
        schematic::MAX_VOLUME
    );
    let mut schematic =
        schematic::to_schematic(&blocks, &path.file_stem().unwrap().to_string_lossy());
    for entity in &entities {
        schematic.add_entity(entity.clone());
    }
    let modes = simulation::classify_world(
        engine,
        &blocks,
        &entities,
        max_ticks,
        &metadata.starting_sequence,
    )?;
    let stats::Verification {
        verified,
        results: engine_results,
    } = stats::verify(
        assumed_mcje_version_support,
        engine,
        &blocks,
        &entities,
        &modes,
        max_ticks,
        cached_engines,
        &metadata.starting_sequence,
    )?;
    let name = fmdb_core::machine_name(&modes);
    let ir = to_snapshot(&schematic)?;
    let viewer = verified_export(&schematic, fmdb_core::VIEWER_MC_VERSION, "litematic")
        .context("prepare renderer interchange")?;
    Ok(Prepared {
        original_sha256,
        original,
        original_filename,
        original_format,
        source_data_version,
        assumed_mcje_version_support,
        name,
        metadata,
        source_path,
        palette: schematic::palette(&blocks),
        blocks,
        dimensions,
        modes,
        verified,
        engine_results,
        ir,
        schematic,
        viewer,
    })
}
