//! Adapter between fmdb and the Ultimate_Model engine `vendor/engines/dryhb-1.8.9` (Minecraft 1.8.9).
//!
//! This file is specific to that one engine. It knows its binary, its block names and its trace format, so it is not a
//! general layer for the other engines in `vendor/engines/`. The engine's own files are never edited: they are an unchanged
//! copy, and everything fmdb needs to bridge the two lives here.
//!
//! # What the engine is
//! A C transcription of the vanilla 1.8.9 server code (pistons, slime, rails, TNT, falling blocks, minecarts, and 1.8
//! mutable collision bounds; no observers, glazed terracotta or honey). It is driven as a subprocess,
//! `umcases start.txt trigger.txt maxTicks` (fmdb's `vendor/engines/dryhb-1.8.9/adapter/adapter.c`: the engine's driver,
//! plus the push counter), and prints a text trace of the world after every tick:
//!
//! ```text
//! T <tick>                       start of a tick (tick 0 = the state before the first tick)
//! B x y z <block> [props] [| TE] a non-air block (and its tile entity) inside the trace window
//! L x y z <tile entity>          tickable tile entity
//! K x y z <block> <time> <prio>  pending scheduled tick; <time> is ABSOLUTE world time
//! Q x y z <block> <id> <param>  queued block event in dispatch order
//! E ...                          entity (positions and motion as exact double bits)
//! R ...                          entity runtime flags and section-entry rank
//! D <type> <six double bits>     mutable collision bounds that differ from tick 0
//! P <n>                          (fmdb's driver only) before a `T` line: the most blocks one piston move carried in that tick
//! ABORT 253|254 at tick N ...    253 = out of scope for the engine, 254 = box or capacity overflow
//! ```
use crate::{engine::Unavailable, simulation::Trial};
use anyhow::{bail, ensure, Context, Result};
use fmdb_core::{Block, Pos};
use std::{collections::HashMap, fmt::Write as _, process::Command};

/// Largest distance of the two sentinel blocks from the machine's bounding box, per axis.
const MAX_PAD: i32 = 40;
/// The engine box edge (`-DBX/-DBY/-DBZ` in `build.rs`) minus its write margin and the trace window.
const USABLE_BOX: i32 = 176;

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
        std::fs::write(&path, include_bytes!(env!("FMDB_UMCASES_MC18")))?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            std::fs::set_permissions(&path, std::fs::Permissions::from_mode(0o700))?;
        }
        Ok(directory)
    })()
    .map_err(|error| Unavailable(format!("unpack bundled MC1.8/Core_tnt engine: {error:#}")))?;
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
    fn cycle_snapshots_preserve_queued_event_order_and_collision_bounds() -> anyhow::Result<()> {
        let snapshot = |tick, x, reverse, height| {
            let mut events = [
                format!("Q {x} 0 0 8 0 5\n"),
                format!("Q {} 0 0 8 1 4\n", x + 1),
            ];
            if reverse {
                events.reverse();
            }
            format!(
                "T {tick}\nB {x} 0 0 sandstone\n{}D 12 0 0 0 3ff0000000000000 {height} 3ff0000000000000\n",
                events.concat()
            )
        };
        let full_height = "3ff0000000000000";
        let first = snapshot(0, 0, false, full_height);
        let sentinels = [(999, 999, 999); 2];
        for different in [
            snapshot(1, 1, true, full_height),
            snapshot(1, 1, false, "3fe0000000000000"),
        ] {
            let trace = first.clone() + &different;
            assert!(analyse_after_startup(&trace, &sentinels, None, 0)?.is_none());
            let repeat = trace + &snapshot(2, 2, false, full_height);
            let cycle = analyse_after_startup(&repeat, &sentinels, None, 0)?.unwrap();
            assert_eq!((cycle.start, cycle.period), (0, 2));
            assert_eq!(cycle.shift, Pos::new(2, 0, 0));
        }
        Ok(())
    }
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
        // Inert full solids: the engine has one (sandstone).
        "cobblestone" | "stone" | "sandstone" => "sandstone".into(),
        "glass" => "glass".into(),
        "cobblestone_wall" => super::wall_line(b, super::Engine::Mc18CoreTnt)?,
        "slime_block" => "slime".into(),
        "redstone_block" => "redstone_block".into(),
        "obsidian" => "obsidian".into(),
        "tnt" => {
            ensure!(flag("unstable") != "true", "unstable TNT is not supported");
            "tnt".into()
        }
        "sand" => "sand".into(),
        "anvil" | "chipped_anvil" | "damaged_anvil" => format!("anvil facing={facing}"),
        "note_block" => "noteblock note=0 powered=0".into(),
        "redstone_lamp" => if flag("lit") == "true" {
            "lit_redstone_lamp"
        } else {
            "redstone_lamp"
        }
        .into(),
        "piston" | "sticky_piston" => {
            format!("{name} facing={facing} extended={}", flag("extended"))
        }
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
            if name == "powered_rail" {
                "golden_rail"
            } else {
                name
            },
            prop(b, "shape", "north_south"),
            flag("powered")
        ),
        _ => bail!("no MC1.8/Core_tnt engine mapping for {}", b.name),
    })
}

/// Natural activation of the block at `trigger`. Everything gets a block update (no observers in 1.8).
pub fn trigger_line(blocks: &[Block], trigger: Pos) -> Result<String> {
    let b = blocks
        .iter()
        .find(|b| b.pos == trigger)
        .context("trigger is not a machine block")?;
    ensure!(
        !b.name.ends_with("observer"),
        "MC1.8/Core_tnt does not support observers"
    );
    Ok(format!("update {} {} {}", trigger.x, trigger.y, trigger.z))
}

/// Free cell for the redstone block of a pulse on the piston at `trigger`: beside it but not in front (a piston ignores power
/// from its front), empty, touching no other machine block and not under a cell next to another piston (quasi-connectivity), so
/// the pulse reaches the trigger piston alone.
fn pulse_cell(blocks: &[Block], trigger: &Block) -> Result<Pos> {
    const DIRS: [(&str, [i32; 3]); 6] = [
        ("down", [0, -1, 0]),
        ("up", [0, 1, 0]),
        ("north", [0, 0, -1]),
        ("south", [0, 0, 1]),
        ("west", [-1, 0, 0]),
        ("east", [1, 0, 0]),
    ];
    let at = |p: Pos| blocks.iter().find(|b| b.pos == p);
    let step = |p: Pos, d: [i32; 3]| Pos::new(p.x + d[0], p.y + d[1], p.z + d[2]);
    let front = prop(trigger, "facing", "north");
    for (name, d) in DIRS {
        let cell = step(trigger.pos, d);
        if name == front || at(cell).is_some() {
            continue;
        }
        let alone = DIRS.iter().all(|(_, e)| {
            let beside = step(cell, *e);
            let quasi = step(beside, [0, -1, 0]);
            let other_piston =
                |p: Pos| at(p).is_some_and(|b| b.pos != trigger.pos && b.name.ends_with("piston"));
            (beside == trigger.pos || at(beside).is_none()) && !other_piston(quasi)
        });
        if alone {
            return Ok(cell);
        }
    }
    bail!("no free cell beside the piston for a pulse")
}

/// Engine input for a machine: the shifted start file, trigger file, and the sentinel positions to ignore in the trace.
struct Input {
    start: String,
    trigger: String,
    sentinels: [(i32, i32, i32); 2],
    /// Where the pulse's redstone block sits in tick 0 (not part of the machine).
    pulse: Option<(i32, i32, i32)>,
}

fn build_input(
    blocks: &[Block],
    entities: &[nucleation::Entity],
    trigger: Pos,
    pulse: bool,
) -> Result<Input> {
    ensure!(!blocks.is_empty(), "empty world");
    let lo = |f: fn(&Pos) -> i32| blocks.iter().map(|b| f(&b.pos)).min().unwrap();
    let hi = |f: fn(&Pos) -> i32| blocks.iter().map(|b| f(&b.pos)).max().unwrap();
    let (x0, x1, z0, z1) = (lo(|p| p.x), hi(|p| p.x), lo(|p| p.z), hi(|p| p.z));
    let (y0, y1) = (lo(|p| p.y), hi(|p| p.y));
    // Sentinels widen the box and the trace window; the wider the machine, the less room is left for them.
    let pad = |lo: i32, hi: i32| ((USABLE_BOX - (hi - lo)).max(0) / 2).min(MAX_PAD);
    let (px, py, pz) = (pad(x0, x1), pad(y0, y1), pad(z0, z1));
    ensure!(
        y1 - y0 < 200,
        "machine too tall for the engine's 0..255 world"
    );
    let dy = 128 - (y0 + y1) / 2; // engine wants y in 0..255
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
        writeln!(
            start,
            "{}",
            crate::entities::line(entity, crate::engine::Engine::Mc18CoreTnt, dy)?
        )?;
    }
    let sentinels = [
        (x0 - px, y0 + dy - py, z0 - pz),
        (x1 + px, y1 + dy + py, z1 + pz),
    ];
    for (x, y, z) in sentinels {
        writeln!(start, "{x} {y} {z} sandstone")?;
    }
    let t = Pos::new(trigger.x, trigger.y + dy, trigger.z);
    let shifted: Vec<Block> = blocks
        .iter()
        .map(|b| Block {
            pos: Pos::new(b.pos.x, b.pos.y + dy, b.pos.z),
            ..b.clone()
        })
        .collect();
    if pulse {
        let piston = shifted
            .iter()
            .find(|b| b.pos == t)
            .context("trigger is not a machine block")?;
        ensure!(
            piston.name.ends_with("piston"),
            "the starting power pulse applies to pistons only"
        );
        let c = pulse_cell(&shifted, piston)?;
        return Ok(Input {
            start,
            trigger: format!("pulse {} {} {}\n", c.x, c.y, c.z),
            sentinels,
            pulse: Some((c.x, c.y, c.z)),
        });
    }
    Ok(Input {
        start,
        trigger: trigger_line(&shifted, t)? + "\n",
        sentinels,
        pulse: None,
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
    run_input(build_input(blocks, entities, trigger, pulse)?, max_ticks, 0)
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
        false,
    )?;
    input.trigger = "noauto\n".into();
    let y0 = blocks.iter().map(|b| b.pos.y).min().unwrap();
    let y1 = blocks.iter().map(|b| b.pos.y).max().unwrap();
    let dy = 128 - (y0 + y1) / 2;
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
            input.pulse,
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
/// open, lit) is ignored, piston heads are not blocks of the machine, and a moving piston counts the block it carries.
/// `rest` is a trace `B` line after its coordinates.
fn body_item(rest: &str) -> Option<String> {
    let (state, entity) = rest.split_once(" | ").unwrap_or((rest, ""));
    let mut tokens = state.split(' ');
    let name = tokens.next()?;
    match name {
        "piston_head" => None,
        "piston_extension" => {
            // `piston <carried block and properties> dir=... ext=... src=... prog=...`
            let carried = entity.strip_prefix("piston ")?;
            let end = carried.find(" dir=").unwrap_or(carried.len());
            body_item(&carried[..end])
        }
        _ => {
            let ignored: &[&str] = match name {
                "piston" | "sticky_piston" => &["extended"],
                "golden_rail" | "activator_rail" | "detector_rail" => &["powered"],
                // Pistons carry the wall's connections computed from its neighbors.
                // The full snapshot still checks these, but only the variant is material.
                "cobblestone_wall" => &["up", "north", "east", "south", "west"],
                "iron_trapdoor" => &["open"],
                "fence_gate" => &["open", "powered"],
                _ => &[],
            };
            let name = if name == "lit_redstone_lamp" {
                "redstone_lamp"
            } else {
                name
            };
            let kept: Vec<&str> = tokens
                .filter(|t| !ignored.iter().any(|k| t.split('=').next() == Some(*k)))
                .collect();
            Some(format!("{name} {}", kept.join(" ")))
        }
    }
}

fn analyse_after_startup(
    trace: &str,
    sentinels: &[(i32, i32, i32); 2],
    pulse: Option<(i32, i32, i32)>,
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
        // the pulse's redstone block is in tick 0 only and is not part of the machine
        let pulse_block = |c: &(char, [i32; 3], &str)| {
            bodies.is_empty() && pulse == Some((c.1[0], c.1[1], c.1[2]))
        };
        let mut body: Vec<String> = cur
            .iter()
            .filter(|c| c.0 == 'B' && !pulse_block(c))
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
    let mut pending_push = 0;
    for line in trace.lines() {
        let (head, rest) = line.split_once(' ').unwrap_or((line, ""));
        match head {
            "T" => {
                if started {
                    flush(&mut cur, &mut state_lines, &mut ticks)?;
                }
                started = true;
                pushes.push(std::mem::take(&mut pending_push));
            }
            "P" => pending_push = rest.trim().parse()?,
            "B" | "K" | "L" | "Q" => {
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
            "E" | "R" | "D" => state_lines.push(line),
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
