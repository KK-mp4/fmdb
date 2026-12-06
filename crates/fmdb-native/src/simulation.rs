use anyhow::{bail, ensure, Context, Result};
use fmdb_core::{
    transform::{transform_block, transformations},
    Block, MovementMode, Pos,
};
use serde::{Deserialize, Serialize};
use std::{collections::BTreeMap, ffi::CStr};

#[repr(C)]
struct NativeBlock {
    x: i32,
    y: i32,
    z: i32,
    state: u32,
}
#[repr(C)]
struct NativeTrial {
    status: i32,
    ticks: u32,
    start: u32,
    period: u32,
    x: i32,
    y: i32,
    z: i32,
    error: [std::ffi::c_char; 256],
}
extern "C" {
    fn fmdb_trial(
        blocks: *const NativeBlock,
        count: usize,
        tx: i32,
        ty: i32,
        tz: i32,
        max_ticks: u32,
        pulse: bool,
        result: *mut NativeTrial,
    );
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct Trial {
    pub status: i32,
    pub ticks: u32,
    pub start: u32,
    pub period: u32,
    pub shift: Pos,
}

fn property<'a>(b: &'a Block, k: &str, default: &'a str) -> &'a str {
    b.properties.get(k).map(String::as_str).unwrap_or(default)
}
fn flag(b: &Block, k: &str) -> u32 {
    u32::from(property(b, k, "false") == "true")
}

pub fn legacy_state(b: &Block) -> Result<u32> {
    let facing = || -> Result<u32> {
        Ok(match property(b, "facing", "north") {
            "down" => 0,
            "up" => 1,
            "north" => 2,
            "south" => 3,
            "west" => 4,
            "east" => 5,
            _ => bail!("invalid facing"),
        })
    };
    let horizontal = || -> Result<u32> {
        Ok(match property(b, "facing", "north") {
            "south" => 0,
            "west" => 1,
            "north" => 2,
            "east" => 3,
            _ => bail!("horizontal-only block has vertical facing"),
        })
    };
    let (id, meta) = match b.name.as_str() {
        "minecraft:stone" => (1, 0),
        "minecraft:glass" => (20, 0),
        "minecraft:slime_block" => (165, 0),
        "minecraft:redstone_block" => (152, 0),
        "minecraft:obsidian" => (49, 0),
        "minecraft:bedrock" => (7, 0),
        "minecraft:barrier" => (166, 0),
        "minecraft:piston" => (33, facing()? | flag(b, "extended") << 3),
        "minecraft:sticky_piston" => (29, facing()? | flag(b, "extended") << 3),
        "minecraft:piston_head" => {
            ensure!(
                property(b, "short", "false") == "false",
                "short piston heads have no persistent 1.12 metadata representation"
            );
            (
                34,
                facing()? | u32::from(property(b, "type", "normal") == "sticky") << 3,
            )
        }
        "minecraft:observer" => (218, facing()? | flag(b, "powered") << 3),
        "minecraft:redstone_lamp" => (if flag(b, "lit") == 1 { 124 } else { 123 }, 0),
        "minecraft:note_block" => (25, 0),
        "minecraft:white_glazed_terracotta" => (235, horizontal()?),
        "minecraft:oak_fence_gate" => (
            107,
            horizontal()? | flag(b, "open") << 2 | flag(b, "powered") << 3,
        ),
        "minecraft:iron_trapdoor" => {
            let dir = match property(b, "facing", "north") {
                "north" => 0,
                "south" => 1,
                "west" => 2,
                "east" => 3,
                _ => bail!("invalid trapdoor facing"),
            };
            (
                167,
                dir | flag(b, "open") << 2 | u32::from(property(b, "half", "bottom") == "top") << 3,
            )
        }
        "minecraft:rail"
        | "minecraft:powered_rail"
        | "minecraft:detector_rail"
        | "minecraft:activator_rail" => {
            let id = match b.name.as_str() {
                "minecraft:rail" => 66,
                "minecraft:powered_rail" => 27,
                "minecraft:detector_rail" => 28,
                _ => 157,
            };
            let shape = match property(b, "shape", "north_south") {
                "north_south" => 0,
                "east_west" => 1,
                "ascending_east" => 2,
                "ascending_west" => 3,
                "ascending_north" => 4,
                "ascending_south" => 5,
                "south_east" => 6,
                "south_west" => 7,
                "north_west" => 8,
                "north_east" => 9,
                _ => bail!("invalid rail shape"),
            };
            ensure!(id == 66 || shape <= 5, "powered rails cannot have corners");
            (
                id,
                shape | if id == 66 { 0 } else { flag(b, "powered") << 3 },
            )
        }
        _ => bail!("no verified 1.12.2 simulator mapping for {}", b.name),
    };
    Ok(id | meta << 8)
}

pub fn trial(blocks: &[Block], trigger: Pos, max_ticks: u32) -> Result<Trial> {
    trial_activation(blocks, trigger, max_ticks, false)
}

/// A fresh world with either a natural update or one temporary piston power pulse.
pub fn trial_activation(
    blocks: &[Block],
    trigger: Pos,
    max_ticks: u32,
    pulse: bool,
) -> Result<Trial> {
    ensure!(
        (1..=1_000_000).contains(&max_ticks),
        "tick budget must be between 1 and 1000000"
    );
    let min_y = blocks
        .iter()
        .map(|b| b.pos.y)
        .min()
        .context("empty world")?;
    let max_y = blocks.iter().map(|b| b.pos.y).max().unwrap();
    ensure!(
        max_y - min_y < 128,
        "machine is too tall for an interior 1.12 world test"
    );
    let y_offset = (256 - (max_y - min_y + 1)) / 2 - min_y;
    let native = blocks
        .iter()
        .map(|b| {
            Ok(NativeBlock {
                x: b.pos.x,
                y: b.pos.y + y_offset,
                z: b.pos.z,
                state: legacy_state(b)?,
            })
        })
        .collect::<Result<Vec<_>>>()?;
    let mut output = NativeTrial {
        status: 0,
        ticks: 0,
        start: 0,
        period: 0,
        x: 0,
        y: 0,
        z: 0,
        error: [0; 256],
    };
    unsafe {
        fmdb_trial(
            native.as_ptr(),
            native.len(),
            trigger.x,
            trigger.y + y_offset,
            trigger.z,
            max_ticks,
            pulse,
            &mut output,
        );
    }
    if output.status == 4 {
        let message = unsafe { CStr::from_ptr(output.error.as_ptr()) }.to_string_lossy();
        bail!("simulator error: {message}");
    }
    ensure!(
        output.status != 2,
        "tick budget exhausted after {} ticks at activation {},{},{}",
        max_ticks,
        trigger.x,
        trigger.y,
        trigger.z
    );
    Ok(Trial {
        status: output.status,
        ticks: output.ticks,
        start: output.start,
        period: output.period,
        shift: Pos::new(output.x, output.y, output.z),
    })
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
    let mut modes = BTreeMap::<(i32, i32, i32, u32), u64>::new();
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
            let result =
                trial_activation(&transformed, transform.apply(activation), max_ticks, pulse)
                    .with_context(|| format!("transformation {index}, piston pulse {pulse}"))?;
            if result.status != 1 {
                continue;
            }
            let shift = transform.inverse().apply(result.shift);
            let key = (shift.x, shift.y, shift.z, result.period);
            if index == 0 {
                modes.entry(key).or_insert(0);
            }
            if let Some(mask) = modes.get_mut(&key) {
                *mask |= 1_u64 << index;
            }
        }
        if index == 0 {
            ensure!(
                !modes.is_empty(),
                "no exact moving cycle preserves every original machine block"
            );
        }
    }
    Ok(modes
        .into_iter()
        .map(|((x, y, z, cycle_gt), transformation_mask)| MovementMode {
            x,
            y,
            z,
            cycle_gt,
            transformation_mask,
        })
        .collect())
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
