//! Adapter between fmdb and the Ultimate_Model engine `vendor/engines/dryhb-b1.7.3` (Minecraft Beta 1.7.3).
//!
//! This file is specific to that one engine. It knows its binary, its block names and its trace format, so it is not a
//! general layer for the other engines in `vendor/engines/`. The engine's own files are never edited: they are an unchanged
//! copy, and everything fmdb needs to bridge the two lives here.
//!
//! # What the engine is
//! A C transcription of the Beta 1.7.3 code (pistons that act inside the neighbour update, rails, powered and detector
//! rails, minecarts, trapdoors; a world 128 blocks high; no redstone blocks, obsidian, TNT, walls or fence gates). It is
//! driven as a subprocess, `umcases start.txt trigger.txt maxTicks` (fmdb's
//! `vendor/engines/dryhb-b1.7.3/adapter/adapter.c`: the engine's driver, plus the push counter), and prints a text trace of
//! the world after every tick. Block states are `<name> <metadata>`:
//!
//! ```text
//! T <tick>                       start of a tick (tick 0 = the state after the trigger, before the first tick)
//! B x y z <name> <meta> [| TE]   a non-air block, or air with leftover metadata, inside the trace window
//! L x y z <tile entity>          tile entity, list order
//! K x y z <name> <time>          pending scheduled tick; <time> is ABSOLUTE world time
//! E ...                          entity (positions and motion as exact double bits)
//! R ...                          (fmdb's driver only) entity state the next tick reads and `E` omits
//! P <n>                          (fmdb's driver only) after a tick's lines: the most blocks one piston move carried
//! ABORT 253|254 at tick N ...    253 = out of scope for the engine, 254 = box or capacity overflow
//! ```
//!
//! Beta has no redstone block, so the starting power pulse is external power on the piston from tick 0 to tick 1, through
//! the same path as a `starting_sequence`.
use crate::{engine::Unavailable, simulation::Trial};
use anyhow::{bail, ensure, Context, Result};
use fmdb_core::{Block, Pos};
use std::{collections::HashMap, fmt::Write as _, process::Command};

/// Largest distance of the two sentinel blocks from the machine's bounding box, per axis.
const MAX_PAD: i32 = 40;
/// The engine box edge (`-DBX/-DBY/-DBZ` in `build.rs`) minus its write margin and the trace window.
const USABLE_BOX: i32 = 176;
/// The tallest machine that leaves room to move inside the 128-block world.
pub(super) const MAX_HEIGHT: u64 = 100;

/// Share the embedded helper between concurrent trials. The final trial removes its private
/// directory; Rust statics do not run destructors, so the registry holds only a weak reference.
fn umcases_program() -> Result<std::sync::Arc<tempfile::TempDir>> {
    use std::sync::{Arc, Mutex, Weak};
    static PROGRAM: Mutex<Weak<tempfile::TempDir>> = Mutex::new(Weak::new());
    let mut slot = PROGRAM.lock().unwrap_or_else(|error| error.into_inner());
    if let Some(directory) = slot.upgrade() {
        return Ok(directory);
    }
    let directory = (|| -> Result<tempfile::TempDir> {
        let directory = tempfile::tempdir()?;
        let path = directory.path().join(if cfg!(windows) {
            "umcases.exe"
        } else {
            "umcases"
        });
        std::fs::write(&path, include_bytes!(env!("FMDB_UMCASES_MCB173")))?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            std::fs::set_permissions(&path, std::fs::Permissions::from_mode(0o700))?;
        }
        Ok(directory)
    })()
    .map_err(|error| Unavailable(format!("unpack bundled MCB1.7.3/Core_rails engine: {error:#}")))?;
    let directory = Arc::new(directory);
    *slot = Arc::downgrade(&directory);
    Ok(directory)
}

#[cfg(test)]
mod helper_tests {
    use super::analyse_after_startup;
    use fmdb_core::Pos;

    #[test]
    fn bundled_helper_is_shared_and_cleaned_up() {
        let first = super::umcases_program().unwrap();
        let second = super::umcases_program().unwrap();
        assert!(std::sync::Arc::ptr_eq(&first, &second));
        let path = first.path().to_owned();
        assert!(path
            .join(if cfg!(windows) {
                "umcases.exe"
            } else {
                "umcases"
            })
            .is_file());
        drop(first);
        assert!(path.exists());
        drop(second);
        assert!(!path.exists());
    }

    #[test]
    fn cycle_snapshots_ignore_air_trails_and_keep_the_largest_push() -> anyhow::Result<()> {
        let snapshot = |tick, x: i32, push| {
            format!(
                "T {tick}\nB {x} 5 0 stone 0\nB {} 5 0 air 3\nP {push}\n",
                x - 1
            )
        };
        let sentinels = [(999, 999, 999); 2];
        let trace = snapshot(0, 0, 3) + &snapshot(1, 1, 1);
        let cycle = analyse_after_startup(&trace, &sentinels, 0)?.unwrap();
        assert_eq!((cycle.start, cycle.period), (0, 1));
        assert_eq!(cycle.shift, Pos::new(1, 0, 0));
        assert_eq!(cycle.minimal_push_limit, 3);
        Ok(())
    }
}

fn prop<'a>(b: &'a Block, k: &str, default: &'a str) -> &'a str {
    b.properties.get(k).map(String::as_str).unwrap_or(default)
}

/// The engine's metadata for a facing: 0 down, 1 up, 2 north, 3 south, 4 west, 5 east.
fn facing_meta(facing: &str) -> Result<u8> {
    ["down", "up", "north", "south", "west", "east"]
        .iter()
        .position(|&name| name == facing)
        .map(|meta| meta as u8)
        .with_context(|| format!("invalid facing {facing}"))
}

/// The engine's metadata for a rail shape.
fn shape_meta(shape: &str, curves: bool) -> Result<u8> {
    [
        "north_south",
        "east_west",
        "ascending_east",
        "ascending_west",
        "ascending_north",
        "ascending_south",
        "south_east",
        "south_west",
        "north_west",
        "north_east",
    ]
    .iter()
    .take(if curves { 10 } else { 6 })
    .position(|&name| name == shape)
    .map(|meta| meta as u8)
    .with_context(|| format!("invalid rail shape {shape}"))
}

/// fmdb block -> `<engine block name> meta=N`.
pub fn block_line(b: &Block) -> Result<String> {
    let facing = prop(b, "facing", "north");
    let flag = |k: &str| prop(b, k, "false") == "true";
    let name = b.name.strip_prefix("minecraft:").unwrap_or(&b.name);
    let shape = prop(b, "shape", "north_south");
    let (engine_name, meta) = match name {
        // Inert full solids: the engine has stone.
        "cobblestone" | "stone" | "sandstone" => ("stone", 0),
        "glass" => ("glass", 0),
        "piston" | "sticky_piston" => (
            name,
            facing_meta(facing)? | if flag("extended") { 8 } else { 0 },
        ),
        "piston_head" => (
            "piston_head",
            facing_meta(facing)?
                | if prop(b, "type", "normal") == "sticky" {
                    8
                } else {
                    0
                },
        ),
        "rail" => ("rail", shape_meta(shape, true)?),
        "powered_rail" | "detector_rail" => (
            name,
            shape_meta(shape, false)? | if flag("powered") { 8 } else { 0 },
        ),
        // fmdb writes every trapdoor as iron_trapdoor. Beta's only sits in the lower half.
        "iron_trapdoor" => {
            ensure!(
                prop(b, "half", "bottom") == "bottom",
                "Beta 1.7.3 has no top-half trapdoor"
            );
            // The attached side, which is opposite to `facing`.
            let side = match facing {
                "north" => 0,
                "south" => 1,
                "west" => 2,
                "east" => 3,
                _ => bail!("invalid trapdoor facing {facing}"),
            };
            ("trapdoor", side | if flag("open") { 4 } else { 0 })
        }
        _ => bail!("no MCB1.7.3/Core_rails engine mapping for {}", b.name),
    };
    Ok(format!("{engine_name} meta={meta}"))
}

/// Natural activation of the block at `trigger`. Everything gets a block update (no observers in Beta).
pub fn trigger_line(blocks: &[Block], trigger: Pos) -> Result<String> {
    let b = blocks
        .iter()
        .find(|b| b.pos == trigger)
        .context("trigger is not a machine block")?;
    ensure!(
        !b.name.ends_with("observer"),
        "MCB1.7.3/Core_rails does not support observers"
    );
    Ok(format!("update {} {} {}", trigger.x, trigger.y, trigger.z))
}

/// The entity's start line. The driver does not parse the saved ground state, so it goes in a comment fmdb's driver reads.
fn entity_lines(entity: &nucleation::Entity, dy: i32) -> Result<String> {
    let kind = entity.id.strip_prefix("minecraft:").unwrap_or(&entity.id);
    ensure!(
        matches!(kind, "minecart" | "chest_minecart" | "furnace_minecart"),
        "no MCB1.7.3/Core_rails engine mapping for entity {}",
        entity.id
    );
    let line = crate::entities::line(entity, crate::engine::Engine::Mcb173CoreRails, dy)?;
    let value = |key: &str| {
        line.split_whitespace()
            .find_map(|token| token.strip_prefix(key)?.strip_prefix('='))
            .with_context(|| format!("entity line has no {key}"))
    };
    Ok(format!(
        "{line}\n#fmdb_entity {} {}",
        value("onground")?,
        value("fall_distance")?
    ))
}

/// The shift that centres the machine in the engine's 0..127 world.
fn vertical_shift(y0: i32, y1: i32) -> i32 {
    64 - (y0 + y1) / 2
}

/// Engine input for a machine: the shifted start file, trigger file, and the sentinel positions to ignore in the trace.
struct Input {
    start: String,
    trigger: String,
    sentinels: [(i32, i32, i32); 2],
}

fn build_input(blocks: &[Block], entities: &[nucleation::Entity], trigger: Pos) -> Result<Input> {
    ensure!(!blocks.is_empty(), "empty world");
    let lo = |f: fn(&Pos) -> i32| blocks.iter().map(|b| f(&b.pos)).min().unwrap();
    let hi = |f: fn(&Pos) -> i32| blocks.iter().map(|b| f(&b.pos)).max().unwrap();
    let (x0, x1, z0, z1) = (lo(|p| p.x), hi(|p| p.x), lo(|p| p.z), hi(|p| p.z));
    let (y0, y1) = (lo(|p| p.y), hi(|p| p.y));
    // Sentinels widen the box and the trace window; the wider the machine, the less room is left for them.
    let pad = |lo: i32, hi: i32| ((USABLE_BOX - (hi - lo)).max(0) / 2).min(MAX_PAD);
    let (px, py, pz) = (pad(x0, x1), pad(y0, y1), pad(z0, z1));
    ensure!(
        ((y1 - y0) as u64) < MAX_HEIGHT,
        "machine too tall for the engine's 0..127 world"
    );
    let dy = vertical_shift(y0, y1);
    let mut start = String::new();
    for b in blocks {
        writeln!(
            start,
            "{} {} {} {}",
            b.pos.x,
            b.pos.y + dy,
            b.pos.z,
            block_line(b)?
        )?;
    }
    for entity in entities {
        writeln!(start, "{}", entity_lines(entity, dy)?)?;
    }
    let sentinels = [
        (x0 - px, (y0 + dy - py).max(1), z0 - pz),
        (x1 + px, (y1 + dy + py).min(126), z1 + pz),
    ];
    for (x, y, z) in sentinels {
        writeln!(start, "{x} {y} {z} stone")?;
    }
    let shifted: Vec<Block> = blocks
        .iter()
        .map(|b| Block {
            pos: Pos::new(b.pos.x, b.pos.y + dy, b.pos.z),
            ..b.clone()
        })
        .collect();
    Ok(Input {
        start,
        trigger: trigger_line(&shifted, Pos::new(trigger.x, trigger.y + dy, trigger.z))? + "\n",
        sentinels,
    })
}

/// Run the engine and turn its trace into a fmdb `Trial`. The tick budget grows until a repeated state shows up.
pub fn trial(
    blocks: &[Block],
    entities: &[nucleation::Entity],
    trigger: Pos,
    max_ticks: u32,
    pulse: bool,
) -> Result<Trial> {
    if !pulse {
        return run_input(build_input(blocks, entities, trigger)?, max_ticks, 0);
    }
    ensure!(
        blocks
            .iter()
            .any(|b| b.pos == trigger && b.name.ends_with("piston")),
        "the starting power pulse applies to pistons only"
    );
    let event = |tick, kind| crate::starting_sequence::Event {
        tick,
        kind,
        x: trigger.x,
        y: trigger.y,
        z: trigger.z,
    };
    trial_events(blocks, entities, &[event(0, 1), event(1, 2)], max_ticks)
}

pub(super) fn trial_events(
    blocks: &[Block],
    entities: &[nucleation::Entity],
    events: &[crate::starting_sequence::Event],
    max_ticks: u32,
) -> Result<Trial> {
    let mut input = build_input(
        blocks,
        entities,
        blocks.first().context("empty world")?.pos,
    )?;
    input.trigger = "noauto\n".into();
    let y0 = blocks.iter().map(|b| b.pos.y).min().unwrap();
    let y1 = blocks.iter().map(|b| b.pos.y).max().unwrap();
    let dy = vertical_shift(y0, y1);
    // The upstream driver has 512 trigger slots. Only two noauto lines are
    // needed for bounds; event comments do not consume those slots.
    for minimum in [true, false] {
        let axis = |f: fn(&crate::starting_sequence::Event) -> i32| {
            let values = events.iter().map(f);
            if minimum {
                values.min().unwrap()
            } else {
                values.max().unwrap()
            }
        };
        writeln!(
            input.trigger,
            "noauto {} {} {}",
            axis(|e| e.x),
            axis(|e| e.y) + dy,
            axis(|e| e.z)
        )?;
    }
    for event in events {
        writeln!(
            input.trigger,
            "#fmdb_start {} {} {} {} {}",
            event.tick,
            event.kind,
            event.x,
            event.y + dy,
            event.z
        )?;
    }
    run_input(
        input,
        max_ticks,
        events.last().context("empty starting_sequence")?.tick + 1,
    )
}

fn run_input(input: Input, max_ticks: u32, min_start: u32) -> Result<Trial> {
    let program = umcases_program()?;
    let bin = program.path().join(if cfg!(windows) {
        "umcases.exe"
    } else {
        "umcases"
    });
    let dir = tempfile::tempdir()?;
    std::fs::write(dir.path().join("start.txt"), &input.start)?;
    std::fs::write(dir.path().join("trigger.txt"), &input.trigger)?;
    let mut budget = 16.min(max_ticks);
    loop {
        let out = {
            let mut attempts = 0;
            loop {
                match Command::new(&bin)
                    .arg(dir.path().join("start.txt"))
                    .arg(dir.path().join("trigger.txt"))
                    .arg(budget.to_string())
                    .output()
                {
                    Ok(out) => break out,
                    Err(error) if error.raw_os_error() == Some(26) && attempts < 10 => {
                        attempts += 1;
                        std::thread::sleep(std::time::Duration::from_millis(10));
                    }
                    Err(error) => return Err(error).with_context(|| format!("run {}", bin.display())),
                }
            }
        };
        ensure!(
            out.status.success(),
            "engine failed: {}",
            String::from_utf8_lossy(&out.stderr)
        );
        if let Some(trial) = analyse_after_startup(
            &String::from_utf8(out.stdout)?,
            &input.sentinels,
            min_start,
        )? {
            return Ok(trial);
        }
        ensure!(
            budget < max_ticks,
            "tick budget exhausted after {max_ticks} ticks without a repeated state"
        );
        budget = budget.saturating_mul(4).min(max_ticks);
    }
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

/// What a block contributes to the machine's body, as in upstream's `bodySignature`: operating state (extended, powered,
/// open) is ignored, piston heads and leftover air metadata are not blocks of the machine, and a moving piston counts the
/// block it carries. `rest` is a trace `B` line after its coordinates: `<name> <meta> [| tile entity]`.
fn body_item(rest: &str) -> Option<String> {
    let (state, entity) = rest.split_once(" | ").unwrap_or((rest, ""));
    let (name, meta) = state.split_once(' ')?;
    let meta: u8 = meta.parse().ok()?;
    let mask = match name {
        "air" | "piston_head" => return None,
        "piston_extension" => {
            // `piston <carried name> meta=N dir=... ext=... head=... prog=...`
            let mut carried = entity.strip_prefix("piston ")?.split(' ');
            let name = carried.next()?;
            let meta = carried.next()?.strip_prefix("meta=")?;
            return body_item(&format!("{name} {meta}"));
        }
        "piston" | "sticky_piston" | "powered_rail" | "detector_rail" => 7,
        "trapdoor" => 3,
        _ => 15,
    };
    Some(format!("{name} {}", meta & mask))
}

fn analyse_after_startup(
    trace: &str,
    sentinels: &[(i32, i32, i32); 2],
    min_start: u32,
) -> Result<Option<Trial>> {
    let mut ticks: Vec<(Pos, Vec<String>)> = Vec::new(); // (origin, normalized lines)
    let mut bodies: Vec<Vec<String>> = Vec::new(); // sorted body items per tick, see `body_item`
    let mut cur: Vec<(char, [i32; 3], &str)> = Vec::new();
    let mut state_lines: Vec<&str> = Vec::new();
    let mut flush = |cur: &mut Vec<(char, [i32; 3], &str)>,
                     state_lines: &mut Vec<&str>,
                     ticks: &mut Vec<(Pos, Vec<String>)>|
     -> Result<()> {
        let now = ticks.len() as i64;
        let o = cur
            .iter()
            .filter(|c| c.0 == 'B')
            .map(|c| c.1)
            .reduce(|a, b| std::array::from_fn(|axis| a[axis].min(b[axis])))
            .unwrap_or([0; 3]);
        // The driver emits blocks in coordinate order. Preserve the dispatch
        // order of scheduled ticks, queued events and tickable tile entities.
        let mut lines: Vec<String> = cur
            .iter()
            .map(|(k, p, rest)| {
                format!(
                    "{k} {} {} {} {}",
                    p[0] - o[0],
                    p[1] - o[1],
                    p[2] - o[2],
                    relative_time(*k, rest, now)
                )
            })
            .collect();
        // Entity order affects collision and inventory updates. Retain it, and compare
        // positions relative to the block origin using their exact IEEE-754 bits.
        for line in state_lines.drain(..) {
            let Some(entity) = line.strip_prefix("E ") else {
                lines.push(line.into());
                continue;
            };
            let mut fields: Vec<String> = entity.split_whitespace().map(str::to_owned).collect();
            ensure!(fields.len() >= 7, "short entity trace line");
            for axis in 0..3 {
                let bits = u64::from_str_radix(&fields[axis + 1], 16)?;
                let relative = f64::from_bits(bits) - f64::from(o[axis]);
                fields[axis + 1] = format!("{:x}", relative.to_bits());
            }
            lines.push(format!("E {}", fields.join(" ")));
        }
        let mut body: Vec<String> = cur
            .iter()
            .filter(|c| c.0 == 'B')
            .filter_map(|c| body_item(c.2))
            .collect();
        body.sort();
        bodies.push(body);
        ticks.push((Pos::new(o[0], o[1], o[2]), lines));
        cur.clear();
        Ok(())
    };
    let mut started = false;
    let mut aborted = None;
    let mut pushes: Vec<u32> = Vec::new(); // most blocks one piston move carried in each tick (`P` lines)
    for line in trace.lines() {
        let (head, rest) = line.split_once(' ').unwrap_or((line, ""));
        match head {
            "T" => {
                if started {
                    flush(&mut cur, &mut state_lines, &mut ticks)?;
                }
                started = true;
                pushes.push(0);
            }
            "P" => {
                *pushes.last_mut().context("push count before any tick")? = rest.trim().parse()?
            }
            "B" | "K" | "L" | "Q" => {
                let mut it = rest.splitn(4, ' ');
                let mut c = [0i32; 3];
                for v in &mut c {
                    *v = it.next().context("short trace line")?.parse()?;
                }
                let tail = it.next().unwrap_or("");
                // Leftover metadata on air is no block, and a trail of it would hide the cycle.
                let trail = head == "B" && tail.starts_with("air ") && !tail.contains(" | ");
                if trail || head == "B" && sentinels.iter().any(|s| [s.0, s.1, s.2] == c) {
                    continue;
                }
                cur.push((head.chars().next().unwrap(), c, tail));
            }
            "E" | "R" => state_lines.push(line),
            "ABORT" => {
                aborted = Some(line);
                // the abort replaces the next tick's dump, so the lines read so far are a complete tick
                break;
            }
            _ => bail!("unexpected trace line {line:?}"),
        }
    }
    if started {
        flush(&mut cur, &mut state_lines, &mut ticks)?;
    }
    let mut seen: HashMap<&[String], usize> = HashMap::new();
    for (t, (_, lines)) in ticks.iter().enumerate() {
        if t < min_start as usize {
            continue;
        }
        if let Some(&s) = seen.get(lines.as_slice()) {
            let (a, b) = (ticks[s].0, ticks[t].0);
            let shift = Pos::new(b.x - a.x, b.y - a.y, b.z - a.z);
            let moving = shift != Pos::new(0, 0, 0);
            if moving && !(s..t).any(|tick| bodies[tick] == bodies[0]) {
                bail!("the repeating cycle never holds the original machine (changed shape)");
            }
            return Ok(Some(Trial {
                status: i32::from(moving),
                ticks: t as u32,
                start: s as u32,
                period: (t - s) as u32,
                shift,
                pinhole_size: 0,
                minimal_push_limit: pushes[..=t].iter().copied().max().unwrap_or(0),
            }));
        }
        seen.insert(lines.as_slice(), t);
    }
    match aborted {
        Some(line) => bail!("engine aborted: {line} (253 = out of scope, 254 = box/capacity: machine left the engine world)"),
        None => Ok(None),
    }
}
