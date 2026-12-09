//! Verified stats. A machine's stats come from the upstream simulator (`simulation::classify`) or from its blocks. A *stat*
//! is verified when something other than its source reproduces it; the result is stored with the machine (`verified`, one
//! list of engine labels per stat) and shown on its page as one green or red line per engine.
//!
//! There are two kinds of stat:
//! - [`CrossEngineStat`]: measured by every [`Engine`]. It is built from an id, a label and one function that says whether
//!   what an engine found for a movement mode ([`Found`]) agrees with the stored mode. Everything else (running the engine on
//!   every activation, matching modes, never marking an engine green for a mode it did not find) is shared. A new
//!   cross-engine stat is one line in [`STATS`], plus a field in [`Found`] if the engine has to measure something new.
//! - [`StaticStat`]: computed once by one fixed source (fmdb's own code, e.g. the block count). It has no engine to compare
//!   against, so it is always verified by that source.
//!
//! How an engine is run: with the machine in its stored orientation, every activation upstream tries is run on the engine
//! (a natural update of each piston and observer, and the starting power pulse on each piston). Each moving cycle (status 1)
//! is a *mode* keyed by its shift and period. When several activations give the same mode, the push limit is the largest of
//! them, as in `simulation::classify`. Modes the machine does not store are ignored.
//!
//! An engine verifies a stat when, for every stored mode, it found that mode and the stat's function agrees. An engine that
//! cannot simulate the machine (a block it has no mapping for, a box overflow, an out-of-scope event, a spent tick budget)
//! simply does not verify it. An engine that cannot run at all ([`Unavailable`]) is an error here, never "not verified":
//! stored results would otherwise depend on which platform imported the machine.
//!
//! The upstream engine produced the stored values, so it verifies every cross-engine stat by construction and is not re-run.
use crate::engine::{Engine, Unavailable};
use anyhow::Result;
use fmdb_core::{Block, MovementMode, StatInfo};
use std::collections::BTreeMap;

/// Shift (x, y, z) and period in game ticks: what identifies a movement mode across engines.
type ModeKey = (i32, i32, i32, u32);

/// What an engine measured for one movement mode.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Found {
    /// The most blocks one piston move carried (the largest over every activation that gave this mode).
    pub minimal_push_limit: u32,
    /// Size of the opening the machine needs to pass through, from the blocks and the engine's shift.
    pub pinhole_size: u32,
}

/// A stat every engine measures and is compared with the stored value.
pub struct CrossEngineStat {
    pub id: &'static str,
    pub label: &'static str,
    /// Does what the engine found for a stored mode agree with that mode?
    agrees: fn(&MovementMode, &Found) -> bool,
}

impl CrossEngineStat {
    pub const fn new(id: &'static str, label: &'static str, agrees: fn(&MovementMode, &Found) -> bool) -> Self {
        Self { id, label, agrees }
    }
}

/// A stat computed once by `source` (shown as its only "engine"), not compared across engines.
pub struct StaticStat {
    pub id: &'static str,
    pub label: &'static str,
    pub source: &'static str,
}

pub enum Stat {
    CrossEngine(CrossEngineStat),
    Static(StaticStat),
}

/// Every verified stat, in display order. The ids are the keys of `Machine::verified`.
pub const STATS: [Stat; 4] = [
    // Finding the mode at all is the verification: it already checks shift and period.
    Stat::CrossEngine(CrossEngineStat::new("movement_modes", "Movement modes", |_, _| true)),
    Stat::CrossEngine(CrossEngineStat::new("minimal_push_limit", "Minimal push limit", |stored, found| {
        stored.minimal_push_limit == Some(found.minimal_push_limit)
    })),
    Stat::CrossEngine(CrossEngineStat::new("pinhole_size", "Pinhole size", |stored, found| {
        stored.pinhole_size == Some(found.pinhole_size)
    })),
    Stat::Static(StaticStat { id: "block_count", label: "Block count", source: "fmdb" }),
];

impl Stat {
    pub fn id(&self) -> &'static str {
        match self {
            Stat::CrossEngine(s) => s.id,
            Stat::Static(s) => s.id,
        }
    }
}

/// The stats and who computes them, as published in the catalog.
pub fn stat_infos() -> Vec<StatInfo> {
    STATS
        .iter()
        .map(|stat| match stat {
            Stat::CrossEngine(s) => StatInfo {
                id: s.id.into(),
                label: s.label.into(),
                engines: Engine::ALL.map(|e| e.label().to_owned()).to_vec(),
            },
            Stat::Static(s) => StatInfo { id: s.id.into(), label: s.label.into(), engines: vec![s.source.into()] },
        })
        .collect()
}

/// Run `engine` on every activation of the machine and collect the modes it finds.
pub fn measure(engine: Engine, blocks: &[Block], max_ticks: u32) -> Result<BTreeMap<ModeKey, Found>> {
    let mut found = BTreeMap::<ModeKey, Found>::new();
    let activations = blocks
        .iter()
        .filter(|b| ["minecraft:piston", "minecraft:sticky_piston", "minecraft:observer"].contains(&b.name.as_str()));
    for block in activations {
        for pulse in [false, true] {
            if pulse && block.name.ends_with("observer") {
                continue;
            }
            match engine.trial(blocks, block.pos, max_ticks, pulse) {
                Ok(t) if t.status == 1 => {
                    let mode = found
                        .entry((t.shift.x, t.shift.y, t.shift.z, t.period))
                        .or_insert(Found { minimal_push_limit: 0, pinhole_size: t.pinhole_size });
                    mode.minimal_push_limit = mode.minimal_push_limit.max(t.minimal_push_limit);
                }
                Ok(_) => {}
                Err(error) if error.is::<Unavailable>() => return Err(error),
                Err(_) => {}
            }
        }
    }
    Ok(found)
}

/// For every stat (by id), the labels of the engines that verify it, in [`Engine::ALL`] order.
pub fn verify(blocks: &[Block], modes: &[MovementMode], max_ticks: u32) -> Result<BTreeMap<String, Vec<String>>> {
    let mut verified: BTreeMap<String, Vec<String>> = BTreeMap::new();
    for stat in &STATS {
        if let Stat::Static(s) = stat {
            verified.insert(s.id.into(), vec![s.source.into()]);
        }
    }
    for engine in Engine::ALL {
        // Upstream produced the stored values.
        let measured = if engine == Engine::Upstream { None } else { Some(measure(engine, blocks, max_ticks)?) };
        for stat in &STATS {
            let Stat::CrossEngine(s) = stat else { continue };
            let ok = measured.as_ref().map_or(true, |found| {
                modes.iter().all(|mode| {
                    found.get(&(mode.x, mode.y, mode.z, mode.cycle_gt)).is_some_and(|f| (s.agrees)(mode, f))
                })
            });
            if ok {
                verified.entry(s.id.into()).or_default().push(engine.label().to_owned());
            }
        }
    }
    Ok(verified)
}

/// One line for the import log: each cross-engine stat with how many of the engines verify it, e.g. `movement_modes 3/3`.
pub fn summary(verified: &BTreeMap<String, Vec<String>>) -> String {
    STATS
        .iter()
        .filter(|stat| matches!(stat, Stat::CrossEngine(_)))
        .map(|stat| format!("{} {}/{}", stat.id(), verified.get(stat.id()).map_or(0, Vec::len), Engine::ALL.len()))
        .collect::<Vec<_>>()
        .join(", ")
}
