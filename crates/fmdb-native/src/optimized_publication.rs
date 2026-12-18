use crate::{
    engine::Engine, export::verified_export, optimization::Variant, schematic, simulation, stats,
};
use anyhow::{ensure, Context, Result};
use fmdb_core::{
    AssumedMcjeVersionSupport, EngineResult, MovementMode, PaletteEntry, VIEWER_MC_VERSION,
};
use nucleation::formats::snapshot::from_snapshot;
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;

#[derive(Debug, Serialize, Deserialize, PartialEq, Eq)]
pub(crate) struct PublishedStats {
    pub palette: Vec<PaletteEntry>,
    pub modes: Vec<MovementMode>,
    pub verified: BTreeMap<String, Vec<String>>,
    pub engine_results: BTreeMap<String, EngineResult>,
}

pub(crate) struct Publication {
    pub stats: PublishedStats,
    pub viewer: Vec<u8>,
    pub isometric: Vec<u8>,
}

pub(crate) fn prepare(
    ir: &[u8],
    variant: &Variant,
    engine: Engine,
    version: AssumedMcjeVersionSupport,
    original_modes: &[MovementMode],
    max_ticks: u32,
) -> Result<(PublishedStats, Vec<u8>)> {
    let schematic = from_snapshot(ir).context("decode optimized snapshot")?;
    let mut blocks = schematic::extract(&schematic)?;
    let dimensions = schematic::rebase(&mut blocks)?;
    ensure!(
        blocks.len() == variant.block_count && dimensions == variant.dimensions,
        "optimized snapshot dimensions or block count differ from its report"
    );
    let entities = crate::entities::extract(&schematic)?;
    let (_, classification) = simulation::classify_machine(
        version,
        engine,
        Some(engine),
        &blocks,
        &entities,
        max_ticks,
        &variant.starting_sequence,
    )?;
    let modes = classification.modes;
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
    let verification = stats::verify(
        version,
        engine,
        &blocks,
        &entities,
        &modes,
        max_ticks,
        &BTreeMap::new(),
        &variant.starting_sequence,
    )?;
    let viewer = verified_export(&schematic, VIEWER_MC_VERSION, "litematic")
        .context("prepare optimized renderer interchange")?;
    Ok((
        PublishedStats {
            palette: schematic::palette(&blocks),
            modes,
            verified: verification.verified,
            engine_results: verification.results,
        },
        viewer,
    ))
}

pub(crate) fn render(
    ir: &[u8],
    variant: &Variant,
    engine: Engine,
    version: AssumedMcjeVersionSupport,
    original_modes: &[MovementMode],
    max_ticks: u32,
) -> Result<Publication> {
    let (stats, viewer) = prepare(ir, variant, engine, version, original_modes, max_ticks)?;
    let isometric = crate::site::render_thumbnail(&viewer, variant.block_count)
        .context("render optimized thumbnail")?;
    Ok(Publication {
        stats,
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
    render(
        ir,
        variant,
        optimization.report.simulation_engine.parse()?,
        prepared.assumed_mcje_version_support,
        &prepared.modes,
        max_ticks,
    )
    .map(Some)
}
