use crate::{export::verified_export, import::Metadata, schematic, simulation, stats};
use anyhow::{ensure, Context, Result};
use fmdb_core::{AssumedMcjeVersionSupport, Block, MovementMode, PaletteEntry, VersionChecks};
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
    pub version_checks: VersionChecks,
    pub optimization: Option<crate::optimization::Optimization>,
    pub(crate) archived_thumbnail: Option<Vec<u8>>,
    pub(crate) archived_publication: Option<crate::optimized_publication::Publication>,
    pub ir: Vec<u8>,
    pub schematic: UniversalSchematic,
    pub viewer: Vec<u8>,
}

#[derive(Default)]
pub(crate) struct PreparationCache<'a> {
    pub checks: Option<&'a VersionChecks>,
    pub archived_optimization: Option<ArchivedOptimization>,
}

pub(crate) struct ArchivedOptimization {
    pub original_ir: Vec<u8>,
    pub original_viewer: Vec<u8>,
    pub original_thumbnail: Vec<u8>,
    pub publication: Option<crate::optimized_publication::Publication>,
    pub modes: Vec<MovementMode>,
    pub optimization: crate::optimization::Optimization,
}

pub(crate) fn prepare_machine(
    path: &Path,
    source_path: String,
    original: Vec<u8>,
    original_sha256: String,
    metadata: Metadata,
    max_ticks: u32,
    cache: PreparationCache<'_>,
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
    let mut entities = crate::entities::extract(&input)?;
    let (origin, _) = schematic::occupied_bounds(&source_blocks)?;
    for entity in &mut entities {
        entity.position.0 -= f64::from(origin.x);
        entity.position.1 -= f64::from(origin.y);
        entity.position.2 -= f64::from(origin.z);
    }
    let mut blocks = schematic::normalize_blocks(source_blocks).context("normalize source")?;
    let assumed_mcje_version_support = metadata.manual_stats.as_ref()
        .map(|stats| stats.assumed_mcje_version_support)
        .unwrap_or_else(|| schematic::assumed_mcje_version_support(&blocks));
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
    let ir = to_snapshot(&schematic)?;
    let version_checks = stats::version_checks(
        assumed_mcje_version_support, &blocks, &entities, max_ticks,
        &metadata.starting_sequence, cache.checks,
    );
    let viewer = verified_export(&schematic, fmdb_core::VIEWER_MC_VERSION, "litematic")
        .context("prepare renderer interchange")?;
    let mut archived_thumbnail = None;
    let mut archived_publication = None;
    let (modes, verification, optimization) = if let Some(stats) = &metadata.manual_stats {
        (stats.movement_modes.clone(), stats::static_verification(), None)
    } else {
        let preferred = crate::engine::Engine::for_machine(assumed_mcje_version_support, &blocks, !entities.is_empty());
        let selected = metadata.selected_engine()?;
        let reuse = cache.archived_optimization.filter(|previous| {
            let engine = selected.unwrap_or(preferred);
            previous.optimization.report.simulation_engine == engine.id()
                && published_proof_matches(&version_checks, engine, &previous.modes)
                && crate::import::snapshots_match(&previous.original_ir, &ir).unwrap_or(false)
        });
        if let Some(previous) = reuse {
            let verification = stats::verification(&version_checks, &previous.modes);
            if viewer == previous.original_viewer {
                archived_thumbnail = Some(previous.original_thumbnail);
            }
            archived_publication = previous.publication;
            (previous.modes, verification, Some(previous.optimization))
        } else {
            let (engine, classification) = simulation::classify_with_checks(
                preferred, selected, &blocks, &entities,
                &metadata.starting_sequence, &version_checks,
            )?;
            let verification = stats::verification(&version_checks, &classification.modes);
            let optimization = crate::optimization::optimize(
                engine, &classification, &blocks, &entities, max_ticks,
                &fmdb_core::machine_name(&classification.modes), metadata.optimization_enabled(),
            )?;
            (classification.modes, verification, Some(optimization))
        }
    };
    let name = fmdb_core::machine_name(&modes);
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
        version_checks,
        optimization,
        archived_thumbnail,
        archived_publication,
        ir,
        schematic,
        viewer,
    })
}

/// A saved transformation proof can be reused when its original orientation yields
/// exactly the same modes and measured geometry under the same pinned simulator.
pub(crate) fn published_proof_matches(
    checks: &VersionChecks,
    engine: crate::engine::Engine,
    modes: &[MovementMode],
) -> bool {
    checks.engines.get(engine.id()).is_some_and(|check| {
        check.result.modes.len() == modes.len() && modes.iter().all(|mode| {
            check.result.modes.iter().any(|found| {
                (found.x, found.y, found.z, Some(found.cycle_gt), Some(found.minimal_push_limit), Some(found.pinhole_size))
                    == (mode.x, mode.y, mode.z, mode.cycle_gt.as_u32(), mode.minimal_push_limit, mode.pinhole_size)
            })
        })
    })
}
