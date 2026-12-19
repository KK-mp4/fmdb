//! Engine-independent geometry and classification policy.
pub use crate::engine::xcom::legacy_state;
pub use crate::engine::Trial;
use crate::{engine::Engine, starting_sequence::StartingStep};
use anyhow::{ensure, Context, Result};
use fmdb_core::{
    transform::{direction, transform_block, transformations, Transform},
    AssumedMcjeVersionSupport, Block, MovementMode, Pos, VersionChecks,
};
use rayon::prelude::*;
use std::{
    collections::{BTreeMap, HashSet},
    fmt,
};

#[derive(Debug)]
struct NoMovingCycle {
    engine: Engine,
    errors: Vec<String>,
}

impl fmt::Display for NoMovingCycle {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            f,
            "no exact moving cycle preserves every original machine block ({})",
            self.engine
        )?;
        if !self.errors.is_empty() {
            write!(f, ": {}", self.errors.join("; "))?;
        }
        Ok(())
    }
}

impl std::error::Error for NoMovingCycle {}

pub fn trial(blocks: &[Block], trigger: Pos, max_ticks: u32) -> Result<Trial> {
    trial_activation(blocks, trigger, max_ticks, false)
}
pub fn trial_activation(
    blocks: &[Block],
    trigger: Pos,
    max_ticks: u32,
    pulse: bool,
) -> Result<Trial> {
    Engine::for_machine(
        crate::schematic::assumed_mcje_version_support(blocks),
        blocks,
        false,
    )
    .trial(blocks, trigger, max_ticks, pulse)
}

pub fn pinhole_size(blocks: &[Block], shift: Pos) -> Result<u32> {
    let displacement = shift.components().map(i64::from);
    let axis = (0..3).max_by_key(|&i| displacement[i].abs()).unwrap();
    let (u, v) = ((axis + 1) % 3, (axis + 2) % 3);
    let scale = displacement[axis];
    let step = scale.abs();
    // Project along the movement onto the plane of the other two axes.
    // Scaled integer coordinates keep diagonal projections exact.
    let project = |pos: Pos| {
        let p = pos.components().map(i64::from);
        (
            scale * p[u] - displacement[u] * p[axis],
            scale * p[v] - displacement[v] * p[axis],
        )
    };

    let mut opening = HashSet::new();
    for block in blocks {
        let (a, b) = project(block.pos);
        opening.insert((a, b));
        match block.name.as_str() {
            "minecraft:slime_block" | "minecraft:honey_block" => {
                opening.extend([(a - step, b), (a + step, b), (a, b - step), (a, b + step)]);
            }
            "minecraft:piston" | "minecraft:sticky_piston" => {
                let (da, db) = project(direction(
                    block
                        .properties
                        .get("facing")
                        .map(String::as_str)
                        .unwrap_or("north"),
                )?);
                opening.insert((a + da, b + db));
            }
            _ => {}
        }
    }
    Ok(opening.len() as u32)
}

pub fn classify(blocks: &[Block], max_ticks: u32) -> Result<Vec<MovementMode>> {
    let version = crate::schematic::assumed_mcje_version_support(blocks);
    let engine = Engine::for_machine(version, blocks, false);
    let (_, classification) = classify_machine(version, engine, None, blocks, &[], max_ticks, &[])?;
    Ok(classification.modes)
}

pub(crate) struct Classification {
    pub modes: Vec<MovementMode>,
    /// Fastest successful startup for each stored mode, in the same order.
    pub starting_sequence: Vec<Vec<StartingStep>>,
    pub startup_ticks: Vec<u32>,
}

pub(crate) fn classify_machine(
    version: AssumedMcjeVersionSupport,
    preferred: Engine,
    selected: Option<Engine>,
    blocks: &[Block],
    entities: &[nucleation::Entity],
    max_ticks: u32,
    starting_sequence: &[Vec<StartingStep>],
) -> Result<(Engine, Classification)> {
    let checks = crate::stats::version_checks(version, blocks, entities, max_ticks, starting_sequence, None);
    classify_with_checks(preferred, selected, blocks, entities, starting_sequence, &checks)
}

pub(crate) fn classify_with_checks(
    preferred: Engine,
    selected: Option<Engine>,
    blocks: &[Block],
    entities: &[nucleation::Entity],
    starting_sequence: &[Vec<StartingStep>],
    checks: &VersionChecks,
) -> Result<(Engine, Classification)> {
    let classify = |engine| classify_world(engine, blocks, entities, checks.max_ticks, starting_sequence);
    let proves_movement = |engine: Engine| checks.engines.get(engine.id()).is_some_and(|check| {
        !check.result.modes.is_empty()
    });
    let describe = |engine: Engine| {
        let Some(check) = checks.engines.get(engine.id()) else {
            return "target release is earlier than the assumed minimum".to_owned();
        };
        if check.result.errors.is_empty() {
            "no exact moving cycle preserves every original machine block".to_owned()
        } else {
            check.result.errors.join("; ")
        }
    };
    if let Some(engine) = selected {
        ensure!(proves_movement(engine), "cannot use {engine} as simulation_engine: {}", describe(engine));
        return Ok((engine, classify(engine)?));
    }
    let mut fallback = Engine::ALL;
    fallback.sort_by(|a, b| b.game_version().cmp(&a.game_version()).then_with(|| a.id().cmp(b.id())));
    let legacy_retry = (preferred == Engine::Upstream).then_some(Engine::Mc18CoreTnt);
    let mut errors = Vec::new();
    for engine in std::iter::once(preferred)
        .chain(legacy_retry)
        .chain(fallback.into_iter().filter(|engine| *engine != preferred && Some(*engine) != legacy_retry))
    {
        if proves_movement(engine) {
            match classify(engine) {
                Ok(classification) => return Ok((engine, classification)),
                Err(error) => errors.push(format!("{engine}: {error:#}")),
            }
        } else {
            errors.push(format!("{engine}: {}", describe(engine)));
        }
    }
    anyhow::bail!("no exact moving cycle preserves every original machine block ({})", errors.join("; "));
}

fn classify_world(
    engine: Engine,
    blocks: &[Block],
    entities: &[nucleation::Entity],
    max_ticks: u32,
    starting_sequence: &[Vec<crate::starting_sequence::StartingStep>],
) -> Result<Classification> {
    let activations = crate::starting_sequence::activations(blocks, starting_sequence, max_ticks)?;
    ensure!(
        !activations.is_empty(),
        "no piston or observer activation points"
    );
    let (_, dimensions) = crate::schematic::occupied_bounds(blocks)?;
    engine.check_dimensions(dimensions)?;
    let _session = engine.session()?;
    let run = |transformed: &[Block],
               transformed_entities: &[nucleation::Entity],
               transform: Transform,
               index: usize|
     -> Result<(Vec<(usize, Trial)>, Vec<String>)> {
        let results: Vec<_> = activations
            .par_iter()
            .map(|activation| {
                activation
                    .transformed(transform)
                    .run(
                        engine,
                        transformed,
                        transformed_entities,
                        max_ticks,
                        index == 0,
                    )
                    .with_context(|| format!("{engine}, transformation {index}"))
            })
            .collect();
        let mut moving = Vec::new();
        let mut errors = Vec::new();
        for (activation, result) in results.into_iter().enumerate() {
            match result {
                Ok(result) if result.status == 1 => moving.push((activation, result)),
                Ok(_) => {}
                Err(error) => {
                    let message = format!("{error:#}");
                    let timed_out = message.contains("tick budget exhausted");
                    // A transformed trial can only confirm a mode already found in the saved
                    // orientation. Keep checking the other activations when a trial is inconclusive.
                    if index != 0 && timed_out {
                        continue;
                    }
                    if error.is::<crate::engine::Unavailable>()
                    {
                        return Err(error);
                    }
                    if errors.len() < 8 && !errors.contains(&message) {
                        errors.push(message);
                    }
                }
            }
        }
        Ok((moving, errors))
    };
    // Decide admission first; other orientations cannot invent an imported mode.
    let (identity, errors) = run(blocks, entities, Transform::IDENTITY, 0)?;
    if identity.is_empty() {
        return Err(NoMovingCycle { engine, errors }.into());
    }
    let mut modes = BTreeMap::<_, MovementMode>::new();
    let mut fastest = BTreeMap::new();
    for (activation, result) in identity {
        let shift = result.shift;
        let key = (shift.x, shift.y, shift.z, result.period);
        let best = fastest.entry(key).or_insert((result.ticks, activation));
        *best = (*best).min((result.ticks, activation));
        let mode = modes.entry(key).or_insert(MovementMode {
            x: shift.x,
            y: shift.y,
            z: shift.z,
            cycle_gt: result.period.into(),
            transformation_mask: 1,
            pinhole_size: None,
            minimal_push_limit: Some(result.minimal_push_limit),
        });
        mode.minimal_push_limit = mode.minimal_push_limit.max(Some(result.minimal_push_limit));
    }
    let transformed: Vec<Result<_>> = transformations()
        .into_par_iter()
        .enumerate()
        .skip(1)
        .map(|(index, transform)| {
            // Each row selects one original axis. Its sign changes the coordinates, not the span.
            let rotated_dimensions = transform
                .0
                .map(|row| dimensions[row.iter().position(|&component| component != 0).unwrap()]);
            if engine.check_dimensions(rotated_dimensions).is_err() {
                return Ok(None);
            }
            let transformed = blocks
                .iter()
                .map(|block| transform_block(block, transform))
                .collect::<Result<Vec<_>>>();
            let transformed_entities = crate::entities::transform(entities, transform);
            let (Ok(transformed), Ok(transformed_entities)) = (transformed, transformed_entities)
            else {
                return Ok(None);
            };
            let (trials, _) = run(&transformed, &transformed_entities, transform, index)?;
            Ok(Some((index, transform, trials)))
        })
        .collect();
    for result in transformed {
        let Some((index, transform, trials)) = result? else {
            continue;
        };
        for (_, result) in trials {
            let shift = transform.inverse().apply(result.shift);
            if let Some(mode) = modes.get_mut(&(shift.x, shift.y, shift.z, result.period)) {
                mode.transformation_mask |= 1_u64 << index;
            }
        }
    }
    for mode in modes.values_mut() {
        mode.pinhole_size = Some(pinhole_size(blocks, Pos::new(mode.x, mode.y, mode.z))?);
    }
    Ok(Classification {
        modes: modes.into_values().collect(),
        startup_ticks: fastest.values().map(|(ticks, _)| *ticks).collect(),
        starting_sequence: fastest
            .into_values()
            .map(|(_, index)| {
                starting_sequence
                    .get(index)
                    .cloned()
                    .unwrap_or_else(|| activations[index].automatic_sequence())
            })
            .collect(),
    })
}

#[cfg(test)]
mod tests {
    #[test]
    fn exact_snapshots_preserve_queue_order_and_machine_body() {
        extern "C" {
            fn fmdb_snapshot_selftest() -> i32;
        }
        assert_eq!(unsafe { fmdb_snapshot_selftest() }, 0);
    }
}
