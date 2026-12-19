//! Shared simulator measurements and cross-engine verification of published stats.
use crate::{
    engine::{Engine, Unavailable},
    simulation::Trial,
};
use anyhow::Result;
use fmdb_core::{AssumedMcjeVersionSupport, Block, CheckStatus, EngineMode, EngineResult, MovementMode, StatInfo, VersionCheck, VersionChecks};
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
    let check = measure_world(engine, blocks, &[], max_ticks, &[]);
    if check.status == CheckStatus::Unavailable {
        return Err(Unavailable(check.result.errors.join("; ")).into());
    }
    Ok(check.result)
}

fn measure_world(
    engine: Engine,
    blocks: &[Block],
    entities: &[nucleation::Entity],
    max_ticks: u32,
    starting_sequence: &[Vec<crate::starting_sequence::StartingStep>],
) -> VersionCheck {
    let mut result = EngineResult { revision: engine.revision(), ..EngineResult::default() };
    let setup = (|| -> Result<_> {
        engine.check_world(blocks, entities)?;
        let jobs = crate::starting_sequence::activations(blocks, starting_sequence, max_ticks)?;
        anyhow::ensure!(!jobs.is_empty(), "no piston or observer activation points");
        Ok(jobs)
    })();
    let jobs = match setup {
        Ok(jobs) => jobs,
        Err(error) => {
            result.errors.push(format!("{error:#}"));
            return VersionCheck { status: CheckStatus::Unsupported, result };
        }
    };
    let _session = match engine.session() {
        Ok(session) => session,
        Err(error) => {
            result.errors.push(format!("{error:#}"));
            return VersionCheck { status: CheckStatus::Unavailable, result };
        }
    };
    let trials: Vec<Result<Trial>> = jobs.par_iter()
        .map(|activation| activation.run(engine, blocks, entities, max_ticks, true))
        .collect();
    let mut found = BTreeMap::<(i32, i32, i32, u32), EngineMode>::new();
    let mut status = CheckStatus::Completed;
    for trial in trials {
        match trial {
            Ok(t) if t.status == 1 => {
                let mode = found.entry((t.shift.x, t.shift.y, t.shift.z, t.period))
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
            Err(error) => {
                if error.is::<Unavailable>() {
                    status = CheckStatus::Unavailable;
                } else if status != CheckStatus::Unavailable {
                    status = CheckStatus::Inconclusive;
                }
                let message = format!("{error:#}");
                if result.errors.len() < MAX_ERRORS && !result.errors.contains(&message) {
                    result.errors.push(message);
                }
            }
        }
    }
    result.modes = found.into_values().collect();
    VersionCheck { status, result }
}

pub(crate) fn version_checks(
    version: AssumedMcjeVersionSupport,
    blocks: &[Block],
    entities: &[nucleation::Entity],
    max_ticks: u32,
    starting_sequence: &[Vec<crate::starting_sequence::StartingStep>],
    cache: Option<&VersionChecks>,
) -> VersionChecks {
    let engines = Engine::ALL.par_iter()
        .filter(|engine| engine.game_version() >= version)
        .map(|&engine| {
            let cached = cache.filter(|checks| checks.max_ticks == max_ticks)
                .and_then(|checks| checks.engines.get(engine.id()))
                .filter(|check| check.status != CheckStatus::Unavailable && check.result.revision == engine.revision());
            let check = cached.cloned().unwrap_or_else(|| {
                measure_world(engine, blocks, entities, max_ticks, starting_sequence)
            });
            (engine.id().to_owned(), check)
        }).collect();
    VersionChecks { max_ticks, engines }
}

pub(crate) fn checks_current(version: AssumedMcjeVersionSupport, checks: &VersionChecks) -> bool {
    let mut eligible = Engine::ALL.into_iter().filter(|engine| engine.game_version() >= version);
    let expected = eligible.clone().count();
    checks.engines.len() == expected && eligible.all(|engine| {
        checks.engines.get(engine.id()).is_some_and(|check| {
            check.status != CheckStatus::Unavailable && check.result.revision == engine.revision()
        })
    })
}

/// The outcome of checking a machine: who verifies each stat, and what every engine measured.
pub struct Verification {
    /// For every stat (by id), the labels of the engines that verify it, in [`Engine::ALL`] order.
    pub verified: BTreeMap<String, Vec<String>>,
    /// For every engine (by label), what it measured. Upstream's entry is the stored modes.
    pub results: BTreeMap<String, EngineResult>,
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
    }
}

/// Compare the measured cycles with the archived stats. These comparisons also serve the
/// existing per-stat verification panel, whose keys are the historical engine labels.
pub(crate) fn verification(
    checks: &VersionChecks,
    modes: &[MovementMode],
) -> Verification {
    let Verification { mut verified, mut results } = static_verification();
    for engine in Engine::ALL {
        let check = checks.engines.get(engine.id());
        let mut result = check.map(|check| check.result.clone()).unwrap_or_else(|| EngineResult {
            revision: engine.revision(),
            modes: Vec::new(),
            errors: vec!["Skipped: target release is earlier than the assumed minimum".into()],
        });
        if let Some(check) = check {
            if matches!(check.status, CheckStatus::Unsupported | CheckStatus::Unavailable) {
                for error in &mut result.errors {
                    *error = format!("Skipped: {error}");
                }
            }
        }
        for stat in &STATS {
            let Stat::CrossEngine(s) = stat else { continue };
            if !modes.is_empty() && modes.iter().all(|mode| {
                result.modes.iter().any(|found| {
                    (found.x, found.y, found.z, Some(found.cycle_gt))
                        == (mode.x, mode.y, mode.z, mode.cycle_gt.as_u32())
                        && (s.agrees)(mode, found)
                })
            }) {
                verified.entry(s.id.into()).or_default().push(engine.label().to_owned());
            }
        }
        results.insert(engine.label().to_owned(), result);
    }
    Verification { verified, results }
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
