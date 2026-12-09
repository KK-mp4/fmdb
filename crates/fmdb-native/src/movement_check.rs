//! Which engines reproduce a machine's movement. The result is stored with the machine (`verified_movement`) and shown on
//! its page.
//!
//! The movement modes of a machine come from the upstream simulator (`simulation::classify`), so it verifies them by
//! construction. Every other [`Engine`] verifies the machine when, with the machine in its stored orientation, some
//! activation makes that engine find a moving cycle with the same shift and period, for every stored mode. The activations
//! are the ones upstream tries: a natural update of a piston or observer, and the starting power pulse on a piston. Extra modes found by the engine are ignored. An engine that cannot simulate the machine (a block it has no
//! mapping for, a box overflow, an out-of-scope event, a spent tick budget) simply does not verify it.
//!
//! An engine that cannot run at all ([`Unavailable`]) is an error here, never "not verified": stored results would
//! otherwise depend on which platform imported the machine.
use crate::engine::{Engine, Unavailable};
use anyhow::Result;
use fmdb_core::{Block, MovementMode};
use std::collections::BTreeSet;

/// Labels (see [`Engine::label`]) of every engine that verifies the movement, in [`Engine::ALL`] order.
pub fn verified_movement(blocks: &[Block], modes: &[MovementMode], max_ticks: u32) -> Result<Vec<String>> {
    let mut verified = Vec::new();
    for engine in Engine::ALL {
        if engine == Engine::Upstream || reproduces(engine, blocks, modes, max_ticks)? {
            verified.push(engine.label().to_owned());
        }
    }
    Ok(verified)
}

/// Does `engine` find every stored mode (shift and period) from some activation?
fn reproduces(engine: Engine, blocks: &[Block], modes: &[MovementMode], max_ticks: u32) -> Result<bool> {
    let mut missing: BTreeSet<_> = modes.iter().map(|m| (m.x, m.y, m.z, m.cycle_gt)).collect();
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
                    missing.remove(&(t.shift.x, t.shift.y, t.shift.z, t.period));
                }
                Ok(_) => {}
                Err(error) if error.is::<Unavailable>() => return Err(error),
                Err(_) => {}
            }
            if missing.is_empty() {
                return Ok(true);
            }
        }
    }
    Ok(missing.is_empty())
}
