//! Adapter between fmdb and the Ultimate_Model engine `vendor/engines/dryhb-26.3` (Minecraft Java 26.3).
//!
//! This file is specific to that one engine. The engine's own files are an unchanged copy; everything fmdb needs to bridge
//! the two lives here and in `vendor/engines/dryhb-26.3/adapter/adapter.c`.
//!
//! # How it is linked
//! `build.rs` compiles `vendor/engines/dryhb-26.3/adapter/adapter.c` into the fmdb binary using clang-cl on MSVC or GCC/Clang
//! elsewhere. That file includes the engine's `drv_cases.c`
//! (reusing its block-line parser) and runs the engine's outcome loop, recording what fmdb needs and the engine's own
//! `umcases --classify` does not print: the tick where the repeating cycle starts and how far the machine moved. It exposes one
//! C function, `fmdb_mc263_trial`, declared below.
//!
//! # Pipeline (`trial`)
//! 1. [`block_line`] turns each fmdb [`Block`] (1.13+ names and properties) into an engine start line,
//!    `x y z name key=value ...` (booleans are `0`/`1`, a piston is `piston sticky=0|1`).
//! 2. The activated piston gets a block update, an observer gets an observer tick in 2 gt. This is the natural activation.
//! 3. `fmdb_mc263_trial` places the world, applies the trigger, runs one tick and then steps until the state repeats
//!    (snapshots equal up to translation, including block-entity progress and pending ticks), the machine stops, or the tick
//!    budget ends.
//! 4. The outcome code becomes a [`Trial`]:
//!    - 250 (flying): status 1, `start` = tick of the earlier snapshot, `period` = ticks between the two snapshots, `shift` =
//!      translation of the lowest corner between them. As upstream requires, some tick of the cycle must hold the machine's
//!      original material (the adapter's `mc263_body`); a machine that loses or gains blocks is an error instead.
//!    - 251 (repeats in place): status 0 with the same cycle fields and a zero shift.
//!    - 0..240 (nothing left pending): status 0, `start` = the tick it died, `period` 1.
//!    - 252 (undecided at the budget), 253 (out of scope) and 254 (box or capacity overflow) are errors.
//!
//! Ticks count from the trigger tick as 1, so they are not the same numbers as `simulation` or `mc112_core_tnt` report.
//! `minimal_push_limit` is the most blocks one piston move carried during the run (the adapter counts them, see
//! `mc263_tick`). `pinhole_size` is left 0 here; `Engine::trial` fills it from the shift for every engine.
//!
//! # Input mapping
//! - Plain `stone` and `cyan_terracotta` become the engine's one inert solid (`sandstone`); every glazed terracotta becomes its
//!   push-only `cyan_glazed_terracotta`.
//! - `note_block` uses its `instrument` (harp, basedrum, hat, bass or snare only; another instrument is an error) and `note`.
//! - Blocks the engine has no mapping for (bedrock, barrier, ...) are an error, never silently replaced. This also protects
//!   the engine: its parser calls `exit()` on a missing key or unknown name, so every key is always supplied here.
//!
//! # Limits
//! - The engine world is a fixed 192x192x192 grid that does not scroll; a machine that reaches the edge stops with 254.
//! - The engine state is global, so calls are serialised with a mutex.
//! - Pulse activation (the upstream starting power pulse) is for pistons only: the adapter makes the piston extend as if
//!   powered with the engine's own extend step, then checks it on real power alone after one tick.
//! - Entities are not supported by this adapter.
//! - Random values are fixed by the engine (all 0), and explosions stop the run with 253.
//!
//! Compare with the upstream simulator and the 1.12 engine: `cargo run --example engines_probe -- <schematic> [maxTicks]`.
use crate::simulation::Trial;
use anyhow::{bail, ensure, Context, Result};
use fmdb_core::{Block, Pos};
use std::fmt::Write as _;

fn prop<'a>(b: &'a Block, k: &str, default: &'a str) -> &'a str {
    b.properties.get(k).map(String::as_str).unwrap_or(default)
}
fn flag(b: &Block, k: &str) -> u8 {
    u8::from(prop(b, k, "false") == "true")
}

/// fmdb block -> `<engine block name> [key=value ...]`.
pub fn block_line(b: &Block) -> Result<String> {
    let facing = prop(b, "facing", "north");
    let name = b.name.strip_prefix("minecraft:").unwrap_or(&b.name);
    Ok(match name {
        "stone" | "cyan_terracotta" | "sandstone" => "sandstone".into(),
        "glass" => "glass".into(),
        "slime_block" | "honey_block" | "redstone_block" | "obsidian" => name.into(),
        "white_glazed_terracotta" => format!("cyan_glazed_terracotta facing={facing}"),
        "observer" => format!("observer facing={facing} powered={}", flag(b, "powered")),
        "piston" | "sticky_piston" => format!(
            "piston sticky={} facing={facing} extended={}",
            u8::from(name == "sticky_piston"),
            flag(b, "extended")
        ),
        "piston_head" => format!(
            "piston_head sticky={} facing={facing} short={}",
            u8::from(prop(b, "type", "normal") == "sticky"),
            flag(b, "short")
        ),
        "note_block" => {
            let instrument = prop(b, "instrument", "harp");
            ensure!(
                ["harp", "basedrum", "hat", "bass", "snare"].contains(&instrument),
                "MC26.3/Core_tnt note blocks support only harp, basedrum, hat, bass and snare, not {instrument}"
            );
            format!(
                "note_block instrument={instrument} note={} powered={}",
                prop(b, "note", "0"),
                flag(b, "powered")
            )
        }
        "redstone_lamp" => format!("redstone_lamp lit={}", flag(b, "lit")),
        "iron_trapdoor" => format!(
            "iron_trapdoor facing={facing} half={} open={} powered={}",
            prop(b, "half", "bottom"),
            flag(b, "open"),
            flag(b, "powered")
        ),
        "oak_fence_gate" => format!(
            "oak_fence_gate facing={facing} open={} powered={} in_wall={}",
            flag(b, "open"),
            flag(b, "powered"),
            flag(b, "in_wall")
        ),
        "rail" => format!("rail shape={}", prop(b, "shape", "north_south")),
        "powered_rail" | "detector_rail" | "activator_rail" => {
            format!(
                "{name} shape={} powered={}",
                prop(b, "shape", "north_south"),
                flag(b, "powered")
            )
        }
        _ => bail!("no MC26.3/Core_tnt engine mapping for {}", b.name),
    })
}

/// Run the engine and turn its outcome into a fmdb `Trial`. Observers are fired, everything else gets a block update.
pub fn trial(blocks: &[Block], trigger: Pos, max_ticks: u32, pulse: bool) -> Result<Trial> {
    ensure!(
        (1..=1_000_000).contains(&max_ticks),
        "tick budget must be between 1 and 1000000"
    );
    let trigger_block = blocks
        .iter()
        .find(|b| b.pos == trigger)
        .context("trigger is not a machine block")?;
    let observer = trigger_block.name.ends_with("observer");
    ensure!(
        !(pulse && observer),
        "the starting power pulse applies to pistons only"
    );
    let kind = if pulse { 2 } else { i32::from(observer) };
    let mut start = String::new();
    for b in blocks {
        writeln!(
            start,
            "{} {} {} {}",
            b.pos.x,
            b.pos.y,
            b.pos.z,
            block_line(b)?
        )?;
    }
    native::run(start, kind, trigger, max_ticks)
}

/// The compiled engine (see `build.rs`).
mod native {
    use super::*;
    use std::ffi::{c_char, CStr, CString};
    use std::sync::Mutex;

    #[repr(C)]
    struct NativeTrial {
        code: i32,
        gt: i32,
        start: i32,
        x: i32,
        y: i32,
        z: i32,
        complete: i32,
        push: i32,
        error: [c_char; 256],
    }
    extern "C" {
        fn fmdb_mc263_trial(
            start_lines: *const c_char,
            kind: i32,
            tx: i32,
            ty: i32,
            tz: i32,
            max_ticks: u32,
            result: *mut NativeTrial,
        );
    }

    /// The engine keeps its world in global state.
    static ENGINE: Mutex<()> = Mutex::new(());

    pub fn run(start: String, kind: i32, trigger: Pos, max_ticks: u32) -> Result<Trial> {
        let start = CString::new(start)?;
        let mut out = NativeTrial {
            code: 0,
            gt: 0,
            start: 0,
            x: 0,
            y: 0,
            z: 0,
            complete: 0,
            push: 0,
            error: [0; 256],
        };
        {
            let _guard = ENGINE.lock().unwrap_or_else(|e| e.into_inner());
            unsafe {
                fmdb_mc263_trial(
                    start.as_ptr(),
                    kind,
                    trigger.x,
                    trigger.y,
                    trigger.z,
                    max_ticks,
                    &mut out,
                )
            };
        }
        let shift = Pos::new(out.x, out.y, out.z);
        match out.code {
            250 if out.complete == 0 => {
                bail!("the repeating cycle never holds the original machine (changed shape)")
            }
            250 | 251 => Ok(Trial {
                status: i32::from(out.code == 250),
                ticks: out.gt as u32,
                start: out.start as u32,
                period: (out.gt - out.start) as u32,
                shift,
                pinhole_size: 0,
                minimal_push_limit: out.push as u32,
            }),
            0..=240 => Ok(Trial {
                status: 0,
                ticks: out.gt as u32,
                start: out.gt as u32,
                period: 1,
                shift: Pos::new(0, 0, 0),
                pinhole_size: 0,
                minimal_push_limit: out.push as u32,
            }),
            252 => bail!("tick budget exhausted after {max_ticks} ticks without a repeated state"),
            code => {
                let message = unsafe { CStr::from_ptr(out.error.as_ptr()) }.to_string_lossy();
                bail!("engine outcome {code}: {message}")
            }
        }
    }
}
