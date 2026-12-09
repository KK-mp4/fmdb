//! Adapter between fmdb and the Ultimate_Model engine `ai/engines/MC1.12/Core_tnt` (Minecraft 1.12.2).
//!
//! This file is specific to that one engine. It knows its binary, its block names and its trace format, so it is not a
//! general layer for the other engines in `ai/engines/`. The engine's own files are never edited: they are an unchanged
//! copy, and everything fmdb needs to bridge the two lives here.
//!
//! # What the engine is
//! A C transcription of the vanilla 1.12.2 server code (pistons, observers, rails, TNT, ...). It is driven as a
//! subprocess, `umcases start.txt trigger.txt maxTicks`, and prints a text trace of the world after every tick:
//!
//! ```text
//! T <tick>                       start of a tick (tick 0 = the state before the first tick)
//! B x y z <block> [props] [| TE] a non-air block (and its tile entity) inside the trace window
//! L x y z <tile entity>          tickable tile entity
//! K x y z <block> <time> <prio>  pending scheduled tick; <time> is ABSOLUTE world time
//! E ...                          entity (not supported here)
//! ABORT 253|254 at tick N ...    253 = out of scope for the engine, 254 = box or capacity overflow
//! ```
//!
//! # Pipeline (`trial`)
//! 1. [`block_line`] turns each fmdb [`Block`] (1.13+ names and properties) into an engine `start.txt` line.
//! 2. [`trigger_line`] turns the activated piston or observer into a `trigger.txt` line.
//! 3. The engine runs for `max_ticks`; the trace is parsed and every tick is normalized for translation
//!    (coordinates relative to the lowest `B` cell, `K` times relative to the current tick).
//! 4. The first tick whose normalized state equals an earlier one ends the search. `start` is the earlier tick,
//!    `period` the difference, `shift` the movement of the lowest block between them. A non-zero shift is status 1
//!    (movement), zero is status 0 (stationary). No repeat within `max_ticks` is an error.
//!
//! The result is the same [`Trial`] struct that `simulation` returns for the upstream C++ simulator, so callers can
//! compare the two. Only statuses 0 and 1 are produced; a spent tick budget or an engine abort is an error, as in
//! `simulation`. `pinhole_size` and `minimal_push_limit` are always 0 here: the engine does not provide them.
//!
//! # Input mapping
//! - Plain `stone` and `cyan_terracotta` become the engine's one inert solid (`sandstone`); every glazed terracotta
//!   becomes its push-only `cyan_glazed_terracotta`. Note blocks start at note 0, unpowered.
//! - Blocks the engine does not have (bedrock, barrier, ...) are an error, never silently replaced.
//! - Y is shifted so the machine sits near y = 128, because the engine wants 0..255.
//! - Triggers: pistons get `update` (a block update), observers get `fire` (an observer tick in 2 gt).
//!
//! # Limits
//! - **World box.** The engine world is a fixed 96x96x96 grid that does not scroll, and the trace only prints the input
//!   bounds +-16. `PAD` inert sentinel blocks are placed at both far corners to widen both, and are ignored when
//!   parsing. A machine can then travel about +-PAD blocks; past that the engine aborts with 254. Large machines
//!   (a few hundred blocks wide) already fail at tick 0. A larger box needs a rebuild of `umcases` with bigger
//!   `-DBX/-DBY/-DBZ`.
//! - **Pulse activation** (the upstream starting power pulse) is not mapped, so `pulse = true` is an error.
//! - **Entities** in the trace (`E` lines) are an error.
//! - **Random values** are fixed by the engine (TNT ignition angle 0); explosions abort with 253.
//! - Results are not guaranteed to equal the upstream simulator: on the catalog they agreed on 131 of 143 completed
//!   trials and differed on 12 (mostly observer triggers); 729 trials failed on the box limit.
//!
//! Build the engine once with `sh ai/engines/MC1.12/Core_tnt/c/build.sh`.
//! Compare with the upstream simulator: `cargo run --example engines_probe -- <schematic> [maxTicks]`.
use crate::{project_root, simulation::Trial};
use anyhow::{bail, ensure, Context, Result};
use fmdb_core::{Block, Pos};
use std::{collections::HashMap, fmt::Write as _, path::PathBuf, process::Command};

/// Distance of the two sentinel blocks from the machine's bounding box, per axis.
const PAD: i32 = 28;

pub fn umcases_path() -> PathBuf {
    project_root().join("ai/engines/MC1.12/Core_tnt/c/umcases")
}

fn prop<'a>(b: &'a Block, k: &str, default: &'a str) -> &'a str {
    b.properties.get(k).map(String::as_str).unwrap_or(default)
}

/// fmdb block -> `<engine block id> [prop=value ...]`.
pub fn block_line(b: &Block) -> Result<String> {
    let facing = prop(b, "facing", "north");
    let flag = |k: &str| prop(b, k, "false");
    let name = b.name.strip_prefix("minecraft:").unwrap_or(&b.name);
    Ok(match name {
        // inert full solids: the engine has one (sandstone); plain terracotta is a normal movable solid
        "stone" | "cyan_terracotta" | "sandstone" => "sandstone".into(),
        "glass" => "glass".into(),
        "slime_block" => "slime".into(),
        "redstone_block" => "redstone_block".into(),
        "obsidian" => "obsidian".into(),
        "note_block" => "noteblock note=0 powered=0".into(),
        "redstone_lamp" => if flag("lit") == "true" { "lit_redstone_lamp" } else { "redstone_lamp" }.into(),
        // every glazed terracotta is the engine's PUSH_ONLY block
        "white_glazed_terracotta" => format!("cyan_glazed_terracotta facing={facing}"),
        "observer" => format!("observer facing={facing} powered={}", flag("powered")),
        "piston" | "sticky_piston" => format!("{name} facing={facing} extended={}", flag("extended")),
        "piston_head" => format!(
            "piston_head facing={facing} short={} type={}",
            flag("short"),
            prop(b, "type", "normal")
        ),
        "iron_trapdoor" => format!(
            "iron_trapdoor facing={facing} half={} open={}",
            prop(b, "half", "bottom"),
            flag("open")
        ),
        "oak_fence_gate" => format!(
            "fence_gate facing={facing} open={} powered={} in_wall={}",
            flag("open"),
            flag("powered"),
            flag("in_wall")
        ),
        "rail" => format!("rail shape={}", prop(b, "shape", "north_south")),
        "powered_rail" | "detector_rail" | "activator_rail" => format!(
            "{} shape={} powered={}",
            if name == "powered_rail" { "golden_rail" } else { name },
            prop(b, "shape", "north_south"),
            flag("powered")
        ),
        _ => bail!("no MC1.12/Core_tnt engine mapping for {}", b.name),
    })
}

/// Natural activation of the block at `trigger`. Observers are fired (tick in 2 gt); everything else gets a block update.
pub fn trigger_line(blocks: &[Block], trigger: Pos) -> Result<String> {
    let b = blocks.iter().find(|b| b.pos == trigger).context("trigger is not a machine block")?;
    let verb = if b.name.ends_with("observer") { "fire" } else { "update" };
    Ok(format!("{verb} {} {} {}", trigger.x, trigger.y, trigger.z))
}

/// Engine input for a machine: the shifted start file, trigger file, and the sentinel positions to ignore in the trace.
struct Input {
    start: String,
    trigger: String,
    sentinels: [(i32, i32, i32); 2],
}

fn build_input(blocks: &[Block], trigger: Pos, pulse: bool) -> Result<Input> {
    ensure!(!pulse, "pulse activation is not mapped for MC1.12/Core_tnt yet");
    ensure!(!blocks.is_empty(), "empty world");
    let lo = |f: fn(&Pos) -> i32| blocks.iter().map(|b| f(&b.pos)).min().unwrap();
    let hi = |f: fn(&Pos) -> i32| blocks.iter().map(|b| f(&b.pos)).max().unwrap();
    let (x0, x1, z0, z1) = (lo(|p| p.x), hi(|p| p.x), lo(|p| p.z), hi(|p| p.z));
    let (y0, y1) = (lo(|p| p.y), hi(|p| p.y));
    ensure!(y1 - y0 + 2 * PAD < 200, "machine too tall for the engine's 0..255 world");
    let dy = 128 - (y0 + y1) / 2; // engine wants y in 0..255
    let mut start = String::new();
    for b in blocks {
        writeln!(start, "{} {} {} {}", b.pos.x, b.pos.y + dy, b.pos.z, block_line(b)?)?;
    }
    let sentinels = [(x0 - PAD, y0 + dy - PAD, z0 - PAD), (x1 + PAD, y1 + dy + PAD, z1 + PAD)];
    for (x, y, z) in sentinels {
        writeln!(start, "{x} {y} {z} sandstone")?;
    }
    let t = Pos::new(trigger.x, trigger.y + dy, trigger.z);
    let shifted: Vec<Block> = blocks.iter().map(|b| Block { pos: Pos::new(b.pos.x, b.pos.y + dy, b.pos.z), ..b.clone() }).collect();
    Ok(Input { start, trigger: trigger_line(&shifted, t)? + "\n", sentinels })
}

/// Run the engine for `max_ticks` and turn its trace into a fmdb `Trial`.
pub fn trial(blocks: &[Block], trigger: Pos, max_ticks: u32, pulse: bool) -> Result<Trial> {
    let bin = umcases_path();
    ensure!(bin.exists(), "engine not built: run `sh ai/engines/MC1.12/Core_tnt/c/build.sh`");
    let input = build_input(blocks, trigger, pulse)?;
    let dir = tempfile::tempdir()?;
    std::fs::write(dir.path().join("start.txt"), &input.start)?;
    std::fs::write(dir.path().join("trigger.txt"), &input.trigger)?;
    let out = Command::new(&bin)
        .arg(dir.path().join("start.txt"))
        .arg(dir.path().join("trigger.txt"))
        .arg(max_ticks.to_string())
        .output()
        .with_context(|| format!("run {}", bin.display()))?;
    ensure!(out.status.success(), "engine failed: {}", String::from_utf8_lossy(&out.stderr));
    analyse(&String::from_utf8(out.stdout)?, &input.sentinels, max_ticks)
}

/// `K x y z <block> <time> <prio>`: the scheduled time is absolute world time; make it relative to the current tick.
fn relative_time(kind: char, rest: &str, now: i64) -> String {
    if kind != 'K' {
        return rest.to_string();
    }
    let mut f: Vec<&str> = rest.split(' ').collect();
    if let Some(t) = f.get(1).and_then(|t| t.parse::<i64>().ok()) {
        let rel = (t - now).to_string();
        f[1] = &rel;
        return f.join(" ");
    }
    rest.to_string()
}

/// One tick of the trace, translation-normalized: lines keyed by coordinates relative to the lowest `B` cell.
fn analyse(trace: &str, sentinels: &[(i32, i32, i32); 2], max_ticks: u32) -> Result<Trial> {
    let mut ticks: Vec<(Pos, Vec<String>)> = Vec::new(); // (origin, normalized lines)
    let mut cur: Vec<(char, [i32; 3], &str)> = Vec::new();
    let flush = |cur: &mut Vec<(char, [i32; 3], &str)>, ticks: &mut Vec<(Pos, Vec<String>)>| {
        let now = ticks.len() as i64;
        let o = cur.iter().filter(|c| c.0 == 'B').fold([i32::MAX; 3], |m, c| [m[0].min(c.1[0]), m[1].min(c.1[1]), m[2].min(c.1[2])]);
        let mut lines: Vec<String> = cur
            .iter()
            .map(|(k, p, rest)| format!("{k} {} {} {} {}", p[0] - o[0], p[1] - o[1], p[2] - o[2], relative_time(*k, rest, now)))
            .collect();
        lines.sort();
        ticks.push((Pos::new(o[0], o[1], o[2]), lines));
        cur.clear();
    };
    let mut started = false;
    for line in trace.lines() {
        let (head, rest) = line.split_once(' ').unwrap_or((line, ""));
        match head {
            "T" => {
                if started {
                    flush(&mut cur, &mut ticks);
                }
                started = true;
            }
            "B" | "K" | "L" => {
                let mut it = rest.splitn(4, ' ');
                let mut c = [0i32; 3];
                for v in &mut c {
                    *v = it.next().context("short trace line")?.parse()?;
                }
                let tail = it.next().unwrap_or("");
                if head == "B" && sentinels.iter().any(|s| [s.0, s.1, s.2] == c) {
                    continue;
                }
                cur.push((head.chars().next().unwrap(), c, tail));
            }
            "E" => bail!("entities in the trace are not mapped (E line)"),
            "ABORT" => bail!("engine aborted: {line} (253 = out of scope, 254 = box/capacity: machine left the engine world)"),
            _ => bail!("unexpected trace line {line:?}"),
        }
    }
    if started {
        flush(&mut cur, &mut ticks);
    }
    let mut seen: HashMap<&[String], usize> = HashMap::new();
    for (t, (_, lines)) in ticks.iter().enumerate() {
        if let Some(&s) = seen.get(lines.as_slice()) {
            let (a, b) = (ticks[s].0, ticks[t].0);
            let shift = Pos::new(b.x - a.x, b.y - a.y, b.z - a.z);
            let moving = shift != Pos::new(0, 0, 0);
            return Ok(Trial {
                status: i32::from(moving),
                ticks: t as u32,
                start: s as u32,
                period: (t - s) as u32,
                shift,
                pinhole_size: 0,
                minimal_push_limit: 0,
            });
        }
        seen.insert(lines.as_slice(), t);
    }
    bail!("tick budget exhausted after {max_ticks} ticks without a repeated state")
}
