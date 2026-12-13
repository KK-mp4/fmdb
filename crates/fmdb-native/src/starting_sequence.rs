//! Finite startup programs. Positions use the rebased schematic's fixed coordinate frame.
use anyhow::{ensure, Result};
use fmdb_core::{transform::Transform, Block, Pos};
use serde::{Deserialize, Deserializer, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(tag = "action", rename_all = "snake_case", deny_unknown_fields)]
pub enum StartingStep {
    Update {
        tick: u32,
        pos: [i32; 3],
    },
    Power {
        tick: u32,
        pos: [i32; 3],
        duration: u32,
    },
}

pub(crate) fn deserialize_sequences<'de, D>(
    deserializer: D,
) -> std::result::Result<Vec<Vec<StartingStep>>, D::Error>
where
    D: Deserializer<'de>,
{
    #[derive(Deserialize)]
    #[serde(untagged)]
    enum Input {
        Sequences(Vec<Vec<StartingStep>>),
        Legacy(Vec<StartingStep>),
    }

    Ok(match Input::deserialize(deserializer)? {
        Input::Sequences(sequences) => sequences,
        Input::Legacy(steps) => vec![steps],
    })
}

/// Shared native representation: update, power on, power off, zero-tick pulse.
/// Equal ticks retain JSON order; a zero-tick pulse includes its own falling edge.
#[derive(Debug, Clone, Copy)]
#[repr(C)]
pub(crate) struct Event {
    pub tick: u32,
    pub kind: i32,
    pub x: i32,
    pub y: i32,
    pub z: i32,
}

pub fn validate(steps: &[StartingStep]) -> Result<()> {
    ensure!(steps.len() <= 256, "starting_sequence exceeds 256 steps");
    for step in steps {
        let (tick, pos, duration) = match *step {
            StartingStep::Update { tick, pos } => (tick, pos, 0),
            StartingStep::Power {
                tick,
                pos,
                duration,
            } => (tick, pos, duration),
        };
        ensure!(
            pos.iter().all(|v| v.unsigned_abs() <= 1024),
            "starting_sequence coordinates must be within -1024..1024"
        );
        ensure!(
            tick.checked_add(duration)
                .is_some_and(|end| end < 1_000_000),
            "starting_sequence exceeds the maximum tick budget"
        );
    }
    Ok(())
}

pub(crate) fn compile(steps: &[StartingStep], max_ticks: u32) -> Result<Vec<Event>> {
    validate(steps)?;
    let mut events = Vec::new();
    for step in steps {
        let (tick, [x, y, z], duration) = match *step {
            StartingStep::Update { tick, pos } => (tick, pos, None),
            StartingStep::Power {
                tick,
                pos,
                duration,
            } => (tick, pos, Some(duration)),
        };
        events.push(Event {
            tick,
            kind: match duration {
                None => 0,
                Some(0) => 3,
                Some(_) => 1,
            },
            x,
            y,
            z,
        });
        if let Some(duration) = duration.filter(|duration| *duration > 0) {
            events.push(Event {
                tick: tick + duration,
                kind: 2,
                x,
                y,
                z,
            });
        }
    }
    events.sort_by_key(|e| e.tick);
    ensure!(
        events.last().is_none_or(|e| e.tick < max_ticks),
        "starting_sequence must finish before the tick budget ({max_ticks})"
    );
    Ok(events)
}

pub(crate) enum Activation {
    Automatic(Pos, bool),
    Sequence(Vec<Event>),
}

pub(crate) fn activations(
    blocks: &[Block],
    sequences: &[Vec<StartingStep>],
    max_ticks: u32,
) -> Result<Vec<Activation>> {
    if !sequences.is_empty() {
        return sequences
            .iter()
            .map(|steps| compile(steps, max_ticks).map(Activation::Sequence))
            .collect();
    }
    Ok(blocks
        .iter()
        .filter(|b| {
            matches!(
                b.name.as_str(),
                "minecraft:piston" | "minecraft:sticky_piston" | "minecraft:observer"
            )
        })
        .flat_map(|b| {
            [(b.pos, false), (b.pos, true)]
                .into_iter()
                .take(if b.name.ends_with("observer") { 1 } else { 2 })
        })
        .map(|(pos, pulse)| Activation::Automatic(pos, pulse))
        .collect())
}

impl Activation {
    pub(crate) fn translated(&self, by: Pos) -> Self {
        match self {
            Self::Automatic(pos, pulse) => {
                Self::Automatic(Pos::new(pos.x + by.x, pos.y + by.y, pos.z + by.z), *pulse)
            }
            Self::Sequence(events) => Self::Sequence(
                events
                    .iter()
                    .map(|e| Event {
                        x: e.x + by.x,
                        y: e.y + by.y,
                        z: e.z + by.z,
                        ..*e
                    })
                    .collect(),
            ),
        }
    }

    pub(crate) fn transformed(&self, transform: Transform) -> Self {
        match self {
            Self::Automatic(pos, pulse) => Self::Automatic(transform.apply(*pos), *pulse),
            Self::Sequence(events) => Self::Sequence(
                events
                    .iter()
                    .map(|event| {
                        let pos = transform.apply(Pos::new(event.x, event.y, event.z));
                        Event {
                            x: pos.x,
                            y: pos.y,
                            z: pos.z,
                            ..*event
                        }
                    })
                    .collect(),
            ),
        }
    }

    pub(crate) fn run(
        &self,
        engine: crate::engine::Engine,
        blocks: &[Block],
        entities: &[nucleation::Entity],
        max_ticks: u32,
        measure: bool,
    ) -> Result<crate::engine::Trial> {
        use anyhow::Context;
        match self {
            Self::Automatic(pos, pulse) => engine
                .trial_world(blocks, entities, *pos, max_ticks, *pulse, measure)
                .with_context(|| format!("activation {pos:?}, piston pulse {pulse}")),
            Self::Sequence(events) => engine
                .trial_events(blocks, entities, events, max_ticks, measure)
                .context("starting_sequence"),
        }
    }
}
