use crate::{
    engine::Engine, export::verified_export, optimization::Variant, schematic, simulation, stats,
};
use anyhow::{ensure, Context, Result};
use fmdb_core::{
    AssumedMcjeVersionSupport, EngineResult, MovementMode, PaletteEntry, VersionChecks, VIEWER_MC_VERSION,
};
use nucleation::formats::snapshot::from_snapshot;
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;

#[derive(Debug, Serialize, Deserialize, PartialEq, Eq)]
pub(crate) struct PublishedStats {
    #[serde(default)]
    pub assumed_min_mcje_version_id: Option<AssumedMcjeVersionSupport>,
    pub palette: Vec<PaletteEntry>,
    pub modes: Vec<MovementMode>,
    pub verified: BTreeMap<String, Vec<String>>,
    pub engine_results: BTreeMap<String, EngineResult>,
}

pub(crate) struct Publication {
    pub stats: PublishedStats,
    pub checks: VersionChecks,
    pub viewer: Vec<u8>,
    pub isometric: Vec<u8>,
}

pub(crate) fn prepare(
    ir: &[u8],
    variant: &Variant,
    engine: Engine,
    original_modes: &[MovementMode],
    max_ticks: u32,
) -> Result<(PublishedStats, VersionChecks, Vec<u8>)> {
    prepare_with_archived(ir, variant, engine, original_modes, max_ticks, None)
}

fn prepare_with_archived(
    ir: &[u8],
    variant: &Variant,
    engine: Engine,
    original_modes: &[MovementMode],
    max_ticks: u32,
    archived: Option<&PublishedStats>,
) -> Result<(PublishedStats, VersionChecks, Vec<u8>)> {
    let schematic = from_snapshot(ir).context("decode optimized snapshot")?;
    let mut blocks = schematic::extract(&schematic)?;
    let dimensions = schematic::rebase(&mut blocks)?;
    ensure!(
        blocks.len() == variant.block_count && dimensions == variant.dimensions,
        "optimized snapshot dimensions or block count differ from its report"
    );
    let entities = crate::entities::extract(&schematic)?;
    let version = schematic::assumed_mcje_version_support(&blocks);
    let checks = stats::version_checks(
        version, &blocks, &entities, max_ticks, &variant.starting_sequence, None,
    );
    let modes = if let Some(saved) = archived.filter(|saved| {
        crate::prepare::published_proof_matches(&checks, engine, &saved.modes)
    }) {
        saved.modes.clone()
    } else {
        simulation::classify_with_checks(
            engine, Some(engine), &blocks, &entities, &variant.starting_sequence, &checks,
        )?.1.modes
    };
    ensure!(
        modes.len() == original_modes.len()
            && modes.len() == variant.pinhole_sizes.len()
            && modes
                .iter()
                .zip(original_modes)
                .zip(&variant.pinhole_sizes)
                .all(
                    |((mode, original), &pinhole)| (mode.x, mode.y, mode.z, &mode.cycle_gt)
                        == (original.x, original.y, original.z, &original.cycle_gt)
                        && mode.pinhole_size == Some(pinhole)
                ),
        "optimized movement modes differ from the saved proof"
    );
    let verification = stats::verification(&checks, &modes);
    let viewer = verified_export(&schematic, VIEWER_MC_VERSION, "litematic")
        .context("prepare optimized renderer interchange")?;
    Ok((
        PublishedStats {
            assumed_min_mcje_version_id: Some(version),
            palette: schematic::palette(&blocks),
            modes,
            verified: verification.verified,
            engine_results: verification.results,
        },
        checks,
        viewer,
    ))
}

pub(crate) fn render(
    ir: &[u8],
    variant: &Variant,
    engine: Engine,
    original_modes: &[MovementMode],
    max_ticks: u32,
) -> Result<Publication> {
    let (stats, checks, viewer) = prepare(ir, variant, engine, original_modes, max_ticks)?;
    let isometric = crate::site::render_thumbnail(&viewer, variant.block_count)
        .context("render optimized thumbnail")?;
    Ok(Publication {
        stats,
        checks,
        viewer,
        isometric,
    })
}

pub(crate) fn render_prepared(
    prepared: &crate::prepare::Prepared,
    max_ticks: u32,
) -> Result<Option<Publication>> {
    let Some(optimization) = &prepared.optimization else {
        return Ok(None);
    };
    let Some(variant) = &optimization.report.variant else {
        return Ok(None);
    };
    let ir = optimization
        .ir
        .as_deref()
        .context("missing optimized snapshot")?;
    let engine = optimization.report.simulation_engine.parse()?;
    let Some(archived) = &prepared.archived_publication else {
        return render(ir, variant, engine, &prepared.modes, max_ticks).map(Some);
    };
    let (stats, checks, viewer) = prepare_with_archived(
        ir, variant, engine, &prepared.modes, max_ticks, Some(&archived.stats),
    )?;
    let isometric = if archived.viewer == viewer {
        archived.isometric.clone()
    } else {
        crate::site::render_thumbnail(&viewer, variant.block_count).context("render optimized thumbnail")?
    };
    Ok(Some(Publication { stats, checks, viewer, isometric }))
}
