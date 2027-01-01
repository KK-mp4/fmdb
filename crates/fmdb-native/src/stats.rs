//! Verified stats. A machine's stats come from its selected simulator or from its blocks. A *stat*
//! is verified when something other than its source reproduces it; the result is stored with the machine (`verified`, one
//! list of engine labels per stat) and shown on its page as one green or red line per engine.
//!
//! There are two kinds of stat:
//! - [`CrossEngineStat`]: measured by every [`Engine`]. It is built from an id, a label and one function that says whether
//!   what an engine found for a movement mode ([`EngineMode`]) agrees with the stored mode. Everything else (running the engine on
//!   every activation, matching modes, never marking an engine green for a mode it did not find) is shared. A new
//!   cross-engine stat is one line in [`STATS`], plus a field in [`EngineMode`] if the engine has to measure something new.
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
//! The selected admission engine produced the stored values and is not re-run here.
//! Engines excluded by the source version or mechanics are recorded as skipped.
//! The other engines are independent, so [`verify`] and [`measure`] share the import's CPU worker pool.
//! The result of each engine (the modes it found and the message of every failed activation) is kept
//! so the website can show what an engine did, not only whether it agreed. It is stamped with the engine's code revision
//! ([`Engine::revision`]): when the machine is imported again only the engines whose code changed are run again.
use crate::{
    engine::{Engine, Unavailable},
    simulation::Trial,
    starting_sequence::StartingStep,
};
use anyhow::Result;
use fmdb_core::{Block, EngineMode, EngineResult, MovementMode, StatInfo};
use rayon::prelude::*;
use std::collections::BTreeMap;

/// A stat every engine measures and is compared with the stored value.
pub struct CrossEngineStat {
    pub id: &'static str,
    pub label: &'static str,
    /// Does what the engine found for a stored mode agree with that mode?
    agrees: fn(&MovementMode, &EngineMode) -> bool,
}

impl CrossEngineStat {
    pub const fn new(
        id: &'static str,
        label: &'static str,
        agrees: fn(&MovementMode, &EngineMode) -> bool,
    ) -> Self {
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
    Stat::CrossEngine(CrossEngineStat::new(
        "movement_modes",
        "Movement modes",
        |_, _| true,
    )),
    Stat::CrossEngine(CrossEngineStat::new(
        "minimal_push_limit",
        "Minimal push limit",
        |stored, found| stored.minimal_push_limit == Some(found.minimal_push_limit),
    )),
    Stat::CrossEngine(CrossEngineStat::new(
        "pinhole_size",
        "Pinhole size",
        |stored, found| stored.pinhole_size == Some(found.pinhole_size),
    )),
    Stat::Static(StaticStat {
        id: "block_count",
        label: "Block count",
        source: "fmdb",
    }),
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
            Stat::Static(s) => StatInfo {
                id: s.id.into(),
                label: s.label.into(),
                engines: vec![s.source.into()],
            },
        })
        .collect()
}

/// Distinct failure messages kept per engine and machine.
const MAX_ERRORS: usize = 8;

/// Run `engine` on every activation of the machine and collect the modes it finds, in parallel. A failing activation is not
/// an error: its message is kept in [`EngineResult::errors`] (in activation order, so the result does not depend on
/// scheduling). Only an engine that cannot run at all ([`Unavailable`]) is an `Err`.
pub fn measure(engine: Engine, blocks: &[Block], max_ticks: u32) -> Result<EngineResult> {
    Ok(measure_world(engine, blocks, &[], max_ticks, &[])?.0)
}

fn measure_world(
    engine: Engine,
    blocks: &[Block],
    entities: &[nucleation::Entity],
    max_ticks: u32,
    starting_sequence: &[Vec<StartingStep>],
) -> Result<(EngineResult, Vec<Vec<StartingStep>>)> {
    let jobs = crate::starting_sequence::activations(blocks, starting_sequence, max_ticks)?;
    if !jobs.is_empty() && !blocks.is_empty() {
        let (_, dimensions) = crate::schematic::occupied_bounds(blocks)?;
        if let Err(error) = engine.check_dimensions(dimensions) {
            let skipped = EngineResult {
                revision: engine.revision(),
                modes: Vec::new(),
                errors: vec![format!("Skipped: {error}")],
            };
            return Ok((skipped, Vec::new()));
        }
    }
    let _session = engine.session()?;
    let trials: Vec<Result<Trial>> = jobs
        .par_iter()
        .map(|activation| activation.run(engine, blocks, entities, max_ticks, true))
        .collect();
    let mut found = BTreeMap::<(i32, i32, i32, u32), EngineMode>::new();
    let mut fastest = BTreeMap::new();
    let mut errors: Vec<String> = Vec::new();
    for (index, trial) in trials.into_iter().enumerate() {
        match trial {
            Ok(t) if t.status == 1 => {
                let key = (t.shift.x, t.shift.y, t.shift.z, t.period);
                let best = fastest.entry(key).or_insert((t.ticks, index));
                *best = (*best).min((t.ticks, index));
                let mode = found
                    .entry(key)
                    .or_insert(EngineMode {
                        x: t.shift.x,
                        y: t.shift.y,
                        z: t.shift.z,
                        cycle_gt: t.period,
                        minimal_push_limit: 0,
                        pinhole_size: t.pinhole_size,
                    });
                mode.minimal_push_limit = mode.minimal_push_limit.max(t.minimal_push_limit);
            }
            Ok(_) => {}
            Err(error) if error.is::<Unavailable>() => return Err(error),
            Err(error) => {
                let message = format!("{error:#}");
                if errors.len() < MAX_ERRORS && !errors.contains(&message) {
                    errors.push(message);
                }
            }
        }
    }
    let launches = fastest
        .into_values()
        .map(|(_, index)| match starting_sequence.get(index) {
            Some(sequence) => sequence.clone(),
            None => jobs[index].automatic_sequence(),
        })
        .collect();
    let result = EngineResult {
        revision: engine.revision(),
        modes: found.into_values().collect(),
        errors,
    };
    Ok((result, launches))
}

/// The outcome of checking a machine: who verifies each stat, and what every engine measured.
pub struct Verification {
    /// For every stat (by id), the labels of the engines that verify it, in [`Engine::ALL`] order.
    pub verified: BTreeMap<String, Vec<String>>,
    /// For every engine (by label), what it measured. Upstream's entry is the stored modes.
    pub results: BTreeMap<String, EngineResult>,
    /// For every engine run here, its fastest successful startup for each of its modes, in the same order.
    /// The primary engine and cached results are missing, because they are not run again.
    pub starting_sequences: BTreeMap<String, Vec<Vec<StartingStep>>>,
}

/// Was any engine result measured by different engine code than the current one?
pub fn stale(results: &BTreeMap<String, EngineResult>) -> bool {
    Engine::ALL
        .iter()
        .any(|e| results.get(e.label()).map(|r| r.revision.as_str()) != Some(e.revision().as_str()))
}

pub(crate) fn static_verification() -> Verification {
    let mut verified = BTreeMap::new();
    for stat in &STATS {
        if let Stat::Static(s) = stat {
            verified.insert(s.id.into(), vec![s.source.into()]);
        }
    }
    Verification {
        verified,
        results: BTreeMap::new(),
        starting_sequences: BTreeMap::new(),
    }
}

/// Check the machine on every engine using the shared worker pool. A result in `cache` (the stored results of
/// the same machine, blocks and tick budget) is reused for an engine whose code has not changed; pass an empty map to measure
/// everything again.
pub fn verify(
    version: fmdb_core::AssumedMcjeVersionSupport,
    primary: Engine,
    blocks: &[Block],
    entities: &[nucleation::Entity],
    modes: &[MovementMode],
    max_ticks: u32,
    cache: &BTreeMap<String, EngineResult>,
    starting_sequence: &[Vec<StartingStep>],
) -> Result<Verification> {
    let measured: Vec<Result<(EngineResult, Vec<Vec<StartingStep>>)>> = Engine::ALL
        .par_iter()
        .map(|&engine| match cache.get(engine.label()) {
            _ if engine.skip_reason(version, primary).is_some() => {
                let skipped = EngineResult {
                    revision: engine.revision(),
                    modes: Vec::new(),
                    errors: vec![engine.skip_reason(version, primary).unwrap().into()],
                };
                Ok((skipped, Vec::new()))
            }
            _ if engine == primary => Ok((source_result(engine, modes), Vec::new())),
            Some(result) if result.revision == engine.revision() => {
                Ok((result.clone(), Vec::new()))
            }
            _ => measure_world(engine, blocks, entities, max_ticks, starting_sequence),
        })
        .collect();
    let Verification {
        mut verified,
        mut results,
        mut starting_sequences,
    } = static_verification();
    for (engine, result) in Engine::ALL.into_iter().zip(measured) {
        let (result, launches) = result?;
        for stat in &STATS {
            let Stat::CrossEngine(s) = stat else { continue };
            let ok = engine.skip_reason(version, primary).is_none()
                && modes.iter().all(|mode| {
                    result
                        .modes
                        .iter()
                        .find(|f| {
                            (f.x, f.y, f.z, Some(f.cycle_gt))
                                == (mode.x, mode.y, mode.z, mode.cycle_gt.as_u32())
                        })
                        .is_some_and(|f| (s.agrees)(mode, f))
                });
            if ok {
                verified
                    .entry(s.id.into())
                    .or_default()
                    .push(engine.label().to_owned());
            }
        }
        results.insert(engine.label().to_owned(), result);
        if !launches.is_empty() {
            starting_sequences.insert(engine.label().to_owned(), launches);
        }
    }
    Ok(Verification {
        verified,
        results,
        starting_sequences,
    })
}

/// The stored modes, as the result of the engine that produced them.
fn source_result(engine: Engine, modes: &[MovementMode]) -> EngineResult {
    EngineResult {
        revision: engine.revision(),
        modes: modes
            .iter()
            .map(|m| EngineMode {
                x: m.x,
                y: m.y,
                z: m.z,
                cycle_gt: m.cycle_gt.as_u32().expect("cycle was simulated"),
                minimal_push_limit: m.minimal_push_limit.unwrap_or(0),
                pinhole_size: m.pinhole_size.unwrap_or(0),
            })
            .collect(),
        errors: Vec::new(),
    }
}

/// One line for the import log: each cross-engine stat with how many of the engines verify it, e.g. `movement_modes 3/3`.
pub fn summary(verified: &BTreeMap<String, Vec<String>>) -> String {
    STATS
        .iter()
        .filter(|stat| matches!(stat, Stat::CrossEngine(_)))
        .map(|stat| {
            format!(
                "{} {}/{}",
                stat.id(),
                verified.get(stat.id()).map_or(0, Vec::len),
                Engine::ALL.len()
            )
        })
        .collect::<Vec<_>>()
        .join(", ")
}
