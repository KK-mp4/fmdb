//! Choice of simulation engine. Every engine answers the same question: given a machine and an activated block, does it
//! move, and with what start, period and shift. The answer is the same [`Trial`] struct for all of them, so a caller can
//! pick an engine by value and run it without knowing which one it is. Besides the cycle (start, period, shift) an engine
//! reports `minimal_push_limit`, the most blocks one piston move carried; `pinhole_size` is filled in here from the shift.
//! `stats` compares what every engine reports with the stored values.
//!
//! To add an engine:
//! 1. write a module with `trial(blocks, trigger, max_ticks, pulse) -> Result<Trial>` (see `dryhb263`), including the
//!    largest push (`minimal_push_limit`);
//! 2. add a variant to [`Engine`], put it in [`Engine::ALL`], and give it an id in [`Engine::id`], a label in
//!    [`Engine::label`] and a line in [`Engine::trial`]. The compiler points at each match that still needs the new variant.
mod dryhb112;
mod dryhb115;
mod dryhb15;
mod dryhb18;
mod dryhb263;
mod dryhb_b173;
pub(crate) mod xcom;
use crate::{
    limits::{DRYHB_BOX_EDGE, DRYHB_MODERN_BOX_EDGE},
    simulation,
};
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct Trial {
    pub status: i32,
    pub ticks: u32,
    pub start: u32,
    pub period: u32,
    pub shift: Pos,
    pub pinhole_size: u32,
    pub minimal_push_limit: u32,
}

use anyhow::{bail, ensure, Result};
use fmdb_core::{AssumedMcjeVersionSupport, Block, Pos};
use nucleation::Entity;
use std::{fmt, str::FromStr};

// The 1.5, 1.8.9 and 1.12.2 drivers use a boolean connection for each side.
fn wall_line(block: &Block, engine: Engine) -> Result<String> {
    let up = u8::from(block.properties.get("up").is_none_or(|v| v == "true"));
    let mut line = format!("cobblestone_wall up={up}");
    for side in ["north", "east", "south", "west"] {
        let height = block.properties.get(side).map_or("none", String::as_str);
        ensure!(
            matches!(height, "none" | "low" | "tall"),
            "invalid wall state {side}={height}"
        );
        if matches!(
            engine,
            Engine::Mc15CoreTnt | Engine::Mc18CoreTnt | Engine::Mc112CoreTnt
        ) {
            line.push_str(&format!(" {side}={}", u8::from(height != "none")));
        } else {
            line.push_str(&format!(" {side}={height}"));
        }
    }
    Ok(line)
}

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
    /// The pinned upstream C++ simulator (`vendor/engines/xcom-1.12.2`).
    Upstream,
    /// `vendor/engines/dryhb-b1.7.3`, run as a subprocess; `build.rs` compiles its program.
    Mcb173CoreRails,
    /// `vendor/engines/dryhb-1.5`, run as a subprocess; `build.rs` compiles its program.
    Mc15CoreTnt,
    /// `vendor/engines/dryhb-1.8.9`, run as a subprocess; `build.rs` compiles its program.
    Mc18CoreTnt,
    /// `vendor/engines/dryhb-1.12.2`, run as a subprocess; `build.rs` compiles its program.
    Mc112CoreTnt,
    /// `vendor/engines/dryhb-1.15.2`, compiled into fmdb (with reusable worker processes for parallel trials).
    Mc115CoreTnt,
    /// `vendor/engines/dryhb-26.3`, compiled into fmdb.
    Mc263CoreTnt,
}

#[allow(dead_code)]
pub(crate) enum Session {
    Mc115(dryhb115::Session),
    Mc263(dryhb263::Session),
}

impl Engine {
    pub const ALL: [Engine; 7] = [
        Engine::Upstream,
        Engine::Mcb173CoreRails,
        Engine::Mc15CoreTnt,
        Engine::Mc18CoreTnt,
        Engine::Mc112CoreTnt,
        Engine::Mc115CoreTnt,
        Engine::Mc263CoreTnt,
    ];

    /// Select before normalization: replacing passive materials must not lower the source's version.
    pub fn for_machine(
        version: AssumedMcjeVersionSupport,
        blocks: &[Block],
        has_entities: bool,
    ) -> Self {
        if version > AssumedMcjeVersionSupport::V1_12 {
            Self::Mc263CoreTnt
        } else if has_entities
            || blocks.iter().any(|b| {
                b.name.ends_with("_wall")
                    || crate::schematic::is_glass_pane(&b.name)
                    || matches!(
                        b.name.as_str(),
                        "minecraft:tnt"
                            | "minecraft:sand"
                            | "minecraft:anvil"
                            | "minecraft:chipped_anvil"
                            | "minecraft:damaged_anvil"
                    )
            })
        {
            Self::Mc112CoreTnt
        } else {
            Self::Upstream
        }
    }

    pub fn skip_reason(
        self,
        version: AssumedMcjeVersionSupport,
        primary: Engine,
    ) -> Option<&'static str> {
        if self == Self::Mcb173CoreRails && version > AssumedMcjeVersionSupport::Beta1_7 {
            Some("Skipped: assumed MCJE version is newer than Beta 1.7")
        } else if self == Self::Mc15CoreTnt && version > AssumedMcjeVersionSupport::V1_5 {
            Some("Skipped: assumed MCJE version is newer than 1.5")
        } else if self == Self::Mc18CoreTnt && version > AssumedMcjeVersionSupport::V1_8 {
            Some("Skipped: assumed MCJE version is newer than 1.8")
        } else if primary == Self::Mc263CoreTnt
            && !matches!(self, Self::Mc115CoreTnt | Self::Mc263CoreTnt)
        {
            Some("Skipped: assumed MCJE version is newer than 1.12")
        } else if primary == Self::Mc112CoreTnt && self == Self::Upstream {
            Some(
                "Skipped: this build requires Dryhb's wall, TNT, falling-block or entity mechanics",
            )
        } else {
            None
        }
    }

    pub(crate) fn check_dimensions(self, dimensions: [u64; 3]) -> Result<()> {
        let edge = match self {
            Self::Upstream => return xcom::check_height(dimensions[1]),
            Self::Mcb173CoreRails => {
                ensure!(
                    dimensions[1] <= dryhb_b173::MAX_HEIGHT,
                    "machine exceeds {self}'s simulation box (maximum {} blocks high)",
                    dryhb_b173::MAX_HEIGHT
                );
                DRYHB_BOX_EDGE
            }
            Self::Mc15CoreTnt | Self::Mc18CoreTnt | Self::Mc112CoreTnt => DRYHB_BOX_EDGE,
            Self::Mc115CoreTnt | Self::Mc263CoreTnt => DRYHB_MODERN_BOX_EDGE,
        };
        // Upstream Dryhb reserves six cells on each face for updates.
        let inner_edge = edge as u64 - 2 * 6;
        ensure!(
            dimensions.into_iter().all(|length| length <= inner_edge),
            "machine exceeds {self}'s simulation box (maximum {inner_edge} occupied blocks per axis)"
        );
        Ok(())
    }

    /// Keep reusable native workers alive for the duration of a batch of trials.
    pub(crate) fn session(self) -> Result<Option<Session>> {
        match self {
            Self::Mc115CoreTnt => dryhb115::session().map(Session::Mc115).map(Some),
            Self::Mc263CoreTnt => dryhb263::session().map(Session::Mc263).map(Some),
            _ => Ok(None),
        }
    }

    /// Stable directory name under `vendor/engines/`. Used on command lines and in output.
    pub const fn id(self) -> &'static str {
        match self {
            Engine::Upstream => "xcom-1.12.2",
            Engine::Mcb173CoreRails => "dryhb-b1.7.3",
            Engine::Mc15CoreTnt => "dryhb-1.5",
            Engine::Mc18CoreTnt => "dryhb-1.8.9",
            Engine::Mc112CoreTnt => "dryhb-1.12.2",
            Engine::Mc115CoreTnt => "dryhb-1.15.2",
            Engine::Mc263CoreTnt => "dryhb-26.3",
        }
    }

    /// Name shown with a machine's verified stats (website and database): game version, then who wrote the engine.
    pub const fn label(self) -> &'static str {
        match self {
            Engine::Upstream => "Java 1.12.2 (Xcom C++)",
            Engine::Mcb173CoreRails => "Java Beta 1.7.3 (dryhb C)",
            Engine::Mc15CoreTnt => "Java 1.5 (dryhb C)",
            Engine::Mc18CoreTnt => "Java 1.8.9 (dryhb C)",
            Engine::Mc112CoreTnt => "Java 1.12.2 (dryhb C)",
            Engine::Mc115CoreTnt => "Java 1.15.2 (dryhb C)",
            Engine::Mc263CoreTnt => "Java 26.3 (dryhb C)",
        }
    }

    /// Hash of everything that decides what this engine measures: its code, fmdb's mapping to it, and the measuring code
    /// shared by all engines. Stored with each result; a different hash means the result must be measured again. It is
    /// separate from `pipeline_revision` because changing an engine must not regenerate thumbnails. Upstream's results are
    /// the stored modes themselves, so they follow the pipeline instead.
    pub fn revision(self) -> String {
        let files: &[&[u8]] = match self {
            Engine::Upstream => return String::new(),
            Engine::Mcb173CoreRails => &[
                include_bytes!("dryhb_b173.rs"),
                include_bytes!("../../../../vendor/engines/dryhb-b1.7.3/adapter/adapter.c"),
                include_bytes!("../../../../vendor/engines/dryhb-b1.7.3/adapter/driver-capacity.patch"),
                include_bytes!("../../../../vendor/engines/dryhb-b1.7.3/upstream/drv_cases.c"),
                include_bytes!("../../../../vendor/engines/dryhb-b1.7.3/upstream/engine/bengine.h"),
                include_bytes!("../../../../vendor/engines/dryhb-b1.7.3/upstream/engine/bent.h"),
            ],
            Engine::Mc15CoreTnt => &[
                include_bytes!("dryhb15.rs"),
                include_bytes!("../../../../vendor/engines/dryhb-1.5/adapter/adapter.c"),
                include_bytes!("../../../../vendor/engines/dryhb-1.5/adapter/ignore-anvil-damage.patch"),
                include_bytes!("../../../../vendor/engines/dryhb-1.5/upstream/drv_cases.c"),
                include_bytes!("../../../../vendor/engines/dryhb-1.5/upstream/engine/umengine.h"),
                include_bytes!("../../../../vendor/engines/dryhb-1.5/upstream/engine/ument.h"),
                include_bytes!("../../../../vendor/engines/dryhb-1.5/upstream/engine/ument_types.h"),
                include_bytes!("../../../../vendor/engines/dryhb-1.5/upstream/engine/sintable.h"),
            ],
            Engine::Mc18CoreTnt => &[
                include_bytes!("dryhb18.rs"),
                include_bytes!("../../../../vendor/engines/dryhb-1.8.9/adapter/adapter.c"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.8.9/adapter/ignore-anvil-damage.patch"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-1.8.9/upstream/drv_cases.c"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.8.9/upstream/engine/umengine.h"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-1.8.9/upstream/engine/ument.h"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.8.9/upstream/engine/ument_types.h"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-1.8.9/upstream/engine/boxes18.h"),
            ],
            Engine::Mc112CoreTnt => &[
                include_bytes!("dryhb112.rs"),
                include_bytes!("../../../../vendor/engines/dryhb-1.12.2/adapter/adapter.c"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.12.2/adapter/ignore-anvil-damage.patch"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-1.12.2/upstream/drv_cases.c"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.12.2/upstream/engine/umengine.h"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-1.12.2/upstream/engine/ument.h"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.12.2/upstream/engine/ument_types.h"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-1.12.2/upstream/engine/boxes12.h"),
            ],
            Engine::Mc115CoreTnt => &[
                include_bytes!("dryhb115.rs"),
                include_bytes!("../../../../vendor/engines/dryhb-1.15.2/adapter/adapter.c"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.15.2/adapter/ignore-anvil-damage.patch"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-1.15.2/upstream/drv_cases.c"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.15.2/upstream/engine/umengine.h"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-1.15.2/upstream/engine/ument.h"),
                include_bytes!("../../../../vendor/engines/dryhb-1.15.2/upstream/engine/umrun.h"),
                include_bytes!("../../../../vendor/engines/dryhb-1.15.2/upstream/engine/umvox.h"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.15.2/upstream/engine/blockshapes115.h"
                ),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-1.15.2/upstream/engine/mthtables115.h"
                ),
            ],
            Engine::Mc263CoreTnt => &[
                include_bytes!("dryhb263.rs"),
                include_bytes!("../../../../vendor/engines/dryhb-26.3/adapter/adapter.c"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-26.3/adapter/ignore-anvil-damage.patch"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-26.3/upstream/drv_cases.c"),
                include_bytes!("../../../../vendor/engines/dryhb-26.3/upstream/engine/umengine.h"),
                include_bytes!("../../../../vendor/engines/dryhb-26.3/upstream/engine/ument.h"),
                include_bytes!("../../../../vendor/engines/dryhb-26.3/upstream/engine/umrun.h"),
                include_bytes!("../../../../vendor/engines/dryhb-26.3/upstream/engine/umvox.h"),
                include_bytes!(
                    "../../../../vendor/engines/dryhb-26.3/upstream/engine/blockshapes.h"
                ),
                include_bytes!("../../../../vendor/engines/dryhb-26.3/upstream/engine/mthtables.h"),
            ],
        };
        let shared: [&[u8]; 7] = [
            include_bytes!("mod.rs"),
            include_bytes!("../entities.rs"),
            include_bytes!("../limits.rs"),
            include_bytes!("../stats.rs"),
            include_bytes!("../../build.rs"),
            include_bytes!("../../../../vendor/engines/compat.h"),
            include_bytes!("../../../../vendor/engines/driver-capacity.patch"),
        ];
        let mut content = Vec::new();
        content.extend_from_slice(include_bytes!("../starting_sequence.rs"));
        content.extend_from_slice(include_bytes!(
            "../../../../vendor/engines/starting-sequence.h"
        ));
        content.extend_from_slice(match self {
            Engine::Mcb173CoreRails => include_bytes!(
                "../../../../vendor/engines/dryhb-b1.7.3/adapter/starting-sequence.patch"
            )
            .as_slice(),
            Engine::Mc15CoreTnt => include_bytes!(
                "../../../../vendor/engines/dryhb-1.5/adapter/starting-sequence.patch"
            )
            .as_slice(),
            Engine::Mc18CoreTnt => include_bytes!(
                "../../../../vendor/engines/dryhb-1.8.9/adapter/starting-sequence.patch"
            )
            .as_slice(),
            Engine::Mc112CoreTnt => include_bytes!(
                "../../../../vendor/engines/dryhb-1.12.2/adapter/starting-sequence.patch"
            )
            .as_slice(),
            Engine::Mc115CoreTnt => include_bytes!(
                "../../../../vendor/engines/dryhb-1.15.2/adapter/starting-sequence.patch"
            )
            .as_slice(),
            Engine::Mc263CoreTnt => include_bytes!(
                "../../../../vendor/engines/dryhb-26.3/adapter/starting-sequence.patch"
            )
            .as_slice(),
            Engine::Upstream => unreachable!(),
        });
        for bytes in shared.iter().chain(files) {
            content.extend_from_slice(&(bytes.len() as u64).to_le_bytes());
            content.extend_from_slice(bytes);
        }
        crate::archive::compatible_engine_revision(crate::sha256(&content))
    }

    /// What the engine can and cannot simulate, as the "Simulator engines" page shows it: the `model.json` stored next to the engine's
    /// code, plus its `label`. Properties and features use the same keys in every file so the page can compare them.
    pub fn model(self) -> Result<serde_json::Value> {
        let text = match self {
            Engine::Upstream => include_str!("../../../../vendor/engines/xcom-1.12.2/model.json"),
            Engine::Mcb173CoreRails => {
                include_str!("../../../../vendor/engines/dryhb-b1.7.3/model.json")
            }
            Engine::Mc15CoreTnt => include_str!("../../../../vendor/engines/dryhb-1.5/model.json"),
            Engine::Mc18CoreTnt => {
                include_str!("../../../../vendor/engines/dryhb-1.8.9/model.json")
            }
            Engine::Mc112CoreTnt => {
                include_str!("../../../../vendor/engines/dryhb-1.12.2/model.json")
            }
            Engine::Mc115CoreTnt => {
                include_str!("../../../../vendor/engines/dryhb-1.15.2/model.json")
            }
            Engine::Mc263CoreTnt => {
                include_str!("../../../../vendor/engines/dryhb-26.3/model.json")
            }
        };
        let mut model: serde_json::Value = serde_json::from_str(text)?;
        anyhow::ensure!(
            model["id"] == self.id(),
            "model.json of {} has id {}",
            self.id(),
            model["id"]
        );
        model["label"] = self.label().into();
        Ok(model)
    }

    /// Run one trial of `blocks` with the block at `trigger` activated (`pulse`: the upstream starting power pulse, which not
    /// every engine supports). Tick numbers are the engine's own; compare period and shift across engines, not `start`.
    pub fn trial(
        self,
        blocks: &[Block],
        trigger: Pos,
        max_ticks: u32,
        pulse: bool,
    ) -> Result<Trial> {
        self.trial_with_measurement(blocks, trigger, max_ticks, pulse, true)
    }

    pub fn trial_with_entities(
        self,
        blocks: &[Block],
        entities: &[Entity],
        trigger: Pos,
        max_ticks: u32,
        pulse: bool,
    ) -> Result<Trial> {
        self.trial_world(blocks, entities, trigger, max_ticks, pulse, true)
    }

    pub(crate) fn trial_with_measurement(
        self,
        blocks: &[Block],
        trigger: Pos,
        max_ticks: u32,
        pulse: bool,
        measure: bool,
    ) -> Result<Trial> {
        self.trial_world(blocks, &[], trigger, max_ticks, pulse, measure)
    }

    pub(crate) fn trial_world(
        self,
        blocks: &[Block],
        entities: &[Entity],
        trigger: Pos,
        max_ticks: u32,
        pulse: bool,
        measure: bool,
    ) -> Result<Trial> {
        anyhow::ensure!(
            (1..=1_000_000).contains(&max_ticks),
            "tick budget must be between 1 and 1000000"
        );
        anyhow::ensure!(entities.len() <= 256, "Dryhb entity limit exceeded (256)");
        let mut trial = match self {
            Engine::Upstream => {
                anyhow::ensure!(entities.is_empty(), "Xcom does not support entities");
                xcom::trial(blocks, trigger, max_ticks, pulse, measure)?
            }
            Engine::Mcb173CoreRails => {
                dryhb_b173::trial(blocks, entities, trigger, max_ticks, pulse)?
            }
            Engine::Mc15CoreTnt => dryhb15::trial(blocks, entities, trigger, max_ticks, pulse)?,
            Engine::Mc18CoreTnt => dryhb18::trial(blocks, entities, trigger, max_ticks, pulse)?,
            Engine::Mc112CoreTnt => dryhb112::trial(blocks, entities, trigger, max_ticks, pulse)?,
            Engine::Mc115CoreTnt => dryhb115::trial(blocks, entities, trigger, max_ticks, pulse)?,
            Engine::Mc263CoreTnt => dryhb263::trial(blocks, entities, trigger, max_ticks, pulse)?,
        };
        // The opening depends only on the blocks and the shift, so it is the same code for every engine.
        if measure && trial.status == 1 {
            trial.pinhole_size = simulation::pinhole_size(blocks, trial.shift)?;
        }
        Ok(trial)
    }

    /// Replay a finite startup program, then prove an unassisted moving cycle.
    pub fn trial_starting_sequence(
        self,
        blocks: &[Block],
        entities: &[Entity],
        sequence: &[crate::starting_sequence::StartingStep],
        max_ticks: u32,
    ) -> Result<Trial> {
        crate::starting_sequence::Activation::from_sequence(sequence, max_ticks)?
            .run(self, blocks, entities, max_ticks, true)
    }

    pub(crate) fn trial_events(
        self,
        blocks: &[Block],
        entities: &[Entity],
        events: &[crate::starting_sequence::Event],
        max_ticks: u32,
        measure: bool,
    ) -> Result<Trial> {
        anyhow::ensure!(
            (1..=1_000_000).contains(&max_ticks),
            "tick budget must be between 1 and 1000000"
        );
        anyhow::ensure!(entities.len() <= 256, "Dryhb entity limit exceeded (256)");
        let mut trial = match self {
            Engine::Upstream => {
                anyhow::ensure!(entities.is_empty(), "Xcom does not support entities");
                xcom::trial_events(blocks, events, max_ticks, measure)?
            }
            Engine::Mcb173CoreRails => {
                dryhb_b173::trial_events(blocks, entities, events, max_ticks)?
            }
            Engine::Mc15CoreTnt => dryhb15::trial_events(blocks, entities, events, max_ticks)?,
            Engine::Mc18CoreTnt => dryhb18::trial_events(blocks, entities, events, max_ticks)?,
            Engine::Mc112CoreTnt => dryhb112::trial_events(blocks, entities, events, max_ticks)?,
            Engine::Mc115CoreTnt => dryhb115::trial_events(blocks, entities, events, max_ticks)?,
            Engine::Mc263CoreTnt => dryhb263::trial_events(blocks, entities, events, max_ticks)?,
        };
        if measure && trial.status == 1 {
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
        let id = match s.to_ascii_lowercase().as_str() {
            "upstream" => "xcom-1.12.2",
            "mcb1.7.3/core_rails" | "dryhb-b1.7" => "dryhb-b1.7.3",
            "mc1.5/core_tnt" => "dryhb-1.5",
            "mc1.8/core_tnt" | "dryhb-1.8" => "dryhb-1.8.9",
            "mc1.12/core_tnt" | "dryhb-1.12" => "dryhb-1.12.2",
            "mc1.15/core_tnt" | "dryhb-1.15" => "dryhb-1.15.2",
            "mc26.3/core_tnt" => "dryhb-26.3",
            _ => s,
        };
        match Engine::ALL
            .into_iter()
            .find(|e| e.id().eq_ignore_ascii_case(id))
        {
            Some(e) => Ok(e),
            None => bail!(
                "unknown engine {s:?}; available: {}",
                Engine::ALL.map(Engine::id).join(", ")
            ),
        }
    }
}
