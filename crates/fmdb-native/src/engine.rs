//! Choice of simulation engine. Every engine answers the same question: given a machine and an activated block, does it
//! move, and with what start, period and shift. The answer is the same [`Trial`] struct for all of them, so a caller can
//! pick an engine by value and run it without knowing which one it is. Besides the cycle (start, period, shift) an engine
//! reports `minimal_push_limit`, the most blocks one piston move carried; `pinhole_size` is filled in here from the shift.
//! `stats` compares what every engine reports with the stored values.
//!
//! To add an engine:
//! 1. write a module with `trial(blocks, trigger, max_ticks, pulse) -> Result<Trial>` (see `mc263_core_tnt`), including the
//!    largest push (`minimal_push_limit`);
//! 2. add a variant to [`Engine`], put it in [`Engine::ALL`], and give it an id in [`Engine::id`], a label in
//!    [`Engine::label`] and a line in [`Engine::trial`]. The compiler points at each match that still needs the new variant.
use crate::{mc112_core_tnt, mc263_core_tnt, simulation, simulation::Trial};
use anyhow::{bail, Result};
use fmdb_core::{Block, Pos};
use std::{fmt, str::FromStr};

/// Returned (inside an `anyhow::Error`) when an engine cannot run at all on this machine, as opposed to failing on one
/// machine: a missing binary or a platform the engine's C does not build on. Callers that store results must not treat it
/// as "this machine failed" (`err.is::<Unavailable>()`).
#[derive(Debug)]
pub struct Unavailable(pub String);
impl fmt::Display for Unavailable {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.0)
    }
}
impl std::error::Error for Unavailable {}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Engine {
    /// The pinned upstream C++ simulator (`vendor/simulator`), the engine the archive uses today.
    Upstream,
    /// `ai/engines/MC1.12/Core_tnt`, run as a subprocess; `build.rs` compiles its program.
    Mc112CoreTnt,
    /// `ai/engines/MC26.3/Core_tnt`, compiled into fmdb.
    Mc263CoreTnt,
}

impl Engine {
    pub const ALL: [Engine; 3] = [Engine::Upstream, Engine::Mc112CoreTnt, Engine::Mc263CoreTnt];

    /// Stable name: `upstream`, or the engine's folder under `ai/engines/`. Used on command lines and in output.
    pub const fn id(self) -> &'static str {
        match self {
            Engine::Upstream => "upstream",
            Engine::Mc112CoreTnt => "MC1.12/Core_tnt",
            Engine::Mc263CoreTnt => "MC26.3/Core_tnt",
        }
    }

    /// Name shown with a machine's verified stats (website and database): game version, then who wrote the engine.
    pub const fn label(self) -> &'static str {
        match self {
            Engine::Upstream => "Java 1.12.2 (Xcom C++)",
            Engine::Mc112CoreTnt => "Java 1.12.2 (dryhb C)",
            Engine::Mc263CoreTnt => "Java 26.3 (dryhb C)",
        }
    }

    /// Run one trial of `blocks` with the block at `trigger` activated (`pulse`: the upstream starting power pulse, which not
    /// every engine supports). Tick numbers are the engine's own; compare period and shift across engines, not `start`.
    pub fn trial(self, blocks: &[Block], trigger: Pos, max_ticks: u32, pulse: bool) -> Result<Trial> {
        let mut trial = match self {
            Engine::Upstream => simulation::trial_activation(blocks, trigger, max_ticks, pulse)?,
            Engine::Mc112CoreTnt => mc112_core_tnt::trial(blocks, trigger, max_ticks, pulse)?,
            Engine::Mc263CoreTnt => mc263_core_tnt::trial(blocks, trigger, max_ticks, pulse)?,
        };
        // The opening depends only on the blocks and the shift, so it is the same code for every engine.
        if trial.status == 1 {
            trial.pinhole_size = simulation::pinhole_size(blocks, trial.shift)?;
        }
        Ok(trial)
    }
}

impl fmt::Display for Engine {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.id())
    }
}

impl FromStr for Engine {
    type Err = anyhow::Error;
    /// Accepts an engine's id, ignoring case.
    fn from_str(s: &str) -> Result<Self> {
        match Engine::ALL.into_iter().find(|e| e.id().eq_ignore_ascii_case(s)) {
            Some(e) => Ok(e),
            None => bail!("unknown engine {s:?}; available: {}", Engine::ALL.map(Engine::id).join(", ")),
        }
    }
}
