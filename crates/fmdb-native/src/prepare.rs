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
    /// For each engine run here, its fastest startup for each of its modes, see `stats`.
    pub starting_sequences:
        std::collections::BTreeMap<String, Vec<Vec<crate::starting_sequence::StartingStep>>>,
    pub optimization: Option<crate::optimization::Optimization>,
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
    let (detected, mut input) = if metadata.manual_stats.is_some() {
        schematic::decode_archive(&original)?
    } else {
        schematic::decode(&original)?
    };
    let source_data_version = if detected == "classic_schematic" {
        None
    } else {
        input
            .metadata
            .source_data_version
            .or(input.metadata.mc_version)
    };
    input.convert_to_canonical();
    let source_blocks = if metadata.manual_stats.is_some() {
        schematic::extract_archive(&input)?
    } else {
        schematic::extract(&input)?
    };
    let assumed_mcje_version_support = metadata
        .manual_stats
        .as_ref()
        .map(|stats| stats.assumed_mcje_version_support)
        .unwrap_or_else(|| schematic::assumed_mcje_version_support(&source_blocks));
    let mut entities = crate::entities::extract(&input)?;
    let engine = crate::engine::Engine::for_machine(
        assumed_mcje_version_support,
        &source_blocks,
        !entities.is_empty(),
    );
    let (origin, _) = schematic::occupied_bounds(&source_blocks)?;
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
    let volume_limit = if metadata.manual_stats.is_some() {
        schematic::MAX_ARCHIVE_VOLUME
    } else {
        schematic::MAX_VOLUME
    };
    ensure!(
        volume <= volume_limit as u64,
        "machine bounding volume exceeds the import volume limit ({volume_limit})"
    );
    let mut schematic =
        schematic::to_schematic(&blocks, &path.file_stem().unwrap().to_string_lossy());
    for entity in &entities {
        schematic.add_entity(entity.clone());
    }
    let (modes, verification, optimization) = if let Some(stats) = &metadata.manual_stats {
        (
            stats.movement_modes.clone(),
            stats::static_verification(),
            None,
        )
    } else {
        let (engine, classification) = simulation::classify_machine(
            assumed_mcje_version_support,
            engine,
            metadata.selected_engine()?,
            &blocks,
            &entities,
            max_ticks,
            &metadata.starting_sequence,
        )?;
        let mut verification = stats::verify(
            assumed_mcje_version_support,
            engine,
            &blocks,
            &entities,
            &classification.modes,
            max_ticks,
            cached_engines,
            &metadata.starting_sequence,
        )?;
        verification.starting_sequences.insert(
            engine.label().to_owned(),
            classification.starting_sequence.clone(),
        );
        let optimization = crate::optimization::optimize(
            engine,
            assumed_mcje_version_support,
            &classification,
            &blocks,
            &entities,
            max_ticks,
            verification
                .verified
                .get("movement_modes")
                .map_or(&[], Vec::as_slice),
            metadata.optimization_enabled(),
        )?;
        (classification.modes, verification, Some(optimization))
    };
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
        verified: verification.verified,
        engine_results: verification.results,
        starting_sequences: verification.starting_sequences,
        optimization,
        ir,
        schematic,
        viewer,
    })
}
