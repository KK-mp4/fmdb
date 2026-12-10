//! Engine-independent geometry and classification policy. Xcom remains the catalog admission engine.
pub use crate::engine::xcom::legacy_state;
use crate::engine::Engine;
pub use crate::engine::Trial;
use anyhow::{ensure, Context, Result};
use fmdb_core::{
    transform::{direction, transform_block, transformations},
    Block, MovementMode, Pos,
};
use std::collections::{BTreeMap, HashSet};

pub fn trial(blocks: &[Block], trigger: Pos, max_ticks: u32) -> Result<Trial> {
    Engine::Upstream.trial(blocks, trigger, max_ticks, false)
}
pub fn trial_activation(
    blocks: &[Block],
    trigger: Pos,
    max_ticks: u32,
    pulse: bool,
) -> Result<Trial> {
    Engine::Upstream.trial(blocks, trigger, max_ticks, pulse)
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
            "minecraft:slime_block" => {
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
    let activations: Vec<_> = blocks
        .iter()
        .filter(|b| {
            [
                "minecraft:piston",
                "minecraft:sticky_piston",
                "minecraft:observer",
            ]
            .contains(&b.name.as_str())
        })
        .flat_map(|b| {
            let mut trials = vec![(b.pos, false)];
            if b.name != "minecraft:observer" {
                trials.push((b.pos, true));
            }
            trials
        })
        .collect();
    ensure!(
        !activations.is_empty(),
        "no piston or observer activation points"
    );
    let mut modes = BTreeMap::<_, MovementMode>::new();
    for (index, transform) in transformations().into_iter().enumerate() {
        let transformed = blocks
            .iter()
            .map(|b| transform_block(b, transform))
            .collect::<Result<Vec<_>>>();
        let transformed = match transformed {
            Ok(b) => b,
            Err(error) if index != 0 => {
                let _ = error;
                continue;
            }
            Err(error) => return Err(error),
        };
        for &(activation, pulse) in &activations {
            let result = Engine::Upstream
                .trial_with_measurement(
                    &transformed,
                    transform.apply(activation),
                    max_ticks,
                    pulse,
                    index == 0,
                )
                .with_context(|| format!("transformation {index}, piston pulse {pulse}"))?;
            if result.status != 1 {
                continue;
            }
            let shift = transform.inverse().apply(result.shift);
            let key = (shift.x, shift.y, shift.z, result.period);
            if index == 0 {
                let mode = modes.entry(key).or_insert(MovementMode {
                    x: shift.x,
                    y: shift.y,
                    z: shift.z,
                    cycle_gt: result.period,
                    transformation_mask: 0,
                    pinhole_size: None,
                    minimal_push_limit: Some(result.minimal_push_limit),
                });
                mode.minimal_push_limit =
                    mode.minimal_push_limit.max(Some(result.minimal_push_limit));
            }
            if let Some(mode) = modes.get_mut(&key) {
                mode.transformation_mask |= 1_u64 << index;
            }
        }
        if index == 0 {
            ensure!(
                !modes.is_empty(),
                "no exact moving cycle preserves every original machine block"
            );
        }
    }
    for mode in modes.values_mut() {
        mode.pinhole_size = Some(pinhole_size(blocks, Pos::new(mode.x, mode.y, mode.z))?);
    }
    Ok(modes.into_values().collect())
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
