//! Wall experiments for the `is_active` and `is_self_returning` behaviour flags.
//!
//! The engines run a fixed world from tick 0 to the end of the tick budget. They cannot change blocks mid-run, and
//! their cycle detection reports the first repeating state. Two consequences:
//! * `is_self_returning` is decidable: put an immovable wall (obsidian) in the flight path close enough to be reached in
//!   the first cycle and see whether the machine comes back with the opposite shift.
//! * `is_active` ("resumes after the wall is removed") is NOT decidable positively, because removing the wall mid-run is
//!   impossible. Only the negative proof exists: if every stopping position ends dead (nothing pending) and no observer
//!   could notice the wall disappearing, the machine cannot resume. This module therefore never returns `Some(true)`.
//!
//! Only machines whose movement modes are single-axis are handled; everything else (and every engine error, unavailable
//! engine, rejected block, or oversize world) yields `None` for that stat.
use crate::{
    engine::{Engine, Trial},
    starting_sequence::{activations, Activation, StartingStep},
};
use fmdb_core::{transform::direction, Block, MovementMode, Pos};
use rayon::prelude::*;
use std::collections::BTreeSet;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Outcome {
    /// Still flying with the original shift (the wall did not stop it, or was not reached).
    Flying,
    Reversed,
    Dead,
    LoopsInPlace,
    Other,
    Failed,
}

fn classify(trial: anyhow::Result<Trial>, shift: Pos) -> Outcome {
    let Ok(t) = trial else {
        return Outcome::Failed;
    };
    let back = Pos::new(-shift.x, -shift.y, -shift.z);
    match (t.status, t.period) {
        (1, _) if t.shift == shift => Outcome::Flying,
        (1, _) if t.shift == back => Outcome::Reversed,
        (0, 1) => Outcome::Dead,
        (0, _) => Outcome::LoopsInPlace,
        _ => Outcome::Other,
    }
}

fn wall(pos: Pos) -> Block {
    Block {
        pos,
        name: "minecraft:obsidian".into(),
        properties: Default::default(),
    }
}

fn combine(results: Vec<Option<bool>>) -> Option<bool> {
    let first = *results.first()?;
    results.iter().all(|r| *r == first).then_some(first).flatten()
}

pub(crate) fn wall_behavior(
    engine: Engine,
    blocks: &[Block],
    entities: &[nucleation::Entity],
    modes: &[MovementMode],
    max_ticks: u32,
    starting_sequence: &[Vec<StartingStep>],
) -> (Option<bool>, Option<bool>) {
    let (mut active, mut returning) = (Vec::new(), Vec::new());
    if modes.is_empty() || blocks.is_empty() {
        return (None, None);
    }
    for mode in modes {
        let (a, r) = single_mode(engine, blocks, entities, mode, max_ticks, starting_sequence)
            .unwrap_or((None, None));
        active.push(a);
        returning.push(r);
    }
    (combine(active), combine(returning))
}

fn single_mode(
    engine: Engine,
    blocks: &[Block],
    entities: &[nucleation::Entity],
    mode: &MovementMode,
    max_ticks: u32,
    starting_sequence: &[Vec<StartingStep>],
) -> anyhow::Result<(Option<bool>, Option<bool>)> {
    let shift = Pos::new(mode.x, mode.y, mode.z);
    let comps = shift.components();
    let axes: Vec<usize> = (0..3).filter(|&i| comps[i] != 0).collect();
    let [axis] = axes[..] else {
        return Ok((None, None));
    };
    let (d, s) = (comps[axis].signum(), comps[axis].abs());
    let (u, v) = ((axis + 1) % 3, (axis + 2) % 3);
    // Room: 3 cells around the machine perpendicular to the flight (wall margin is 2) and enough along it for walls
    // placed 2*s beyond the front plus the machine's travel behind it.
    let mut offset = [3; 3];
    offset[axis] = 2 * s + 6;
    let by = Pos::new(offset[0], offset[1], offset[2]);
    let at = |pos: Pos| -> Pos { Pos::new(pos.x + by.x, pos.y + by.y, pos.z + by.z) };
    let mut base: Vec<Block> = blocks
        .iter()
        .map(|b| Block {
            pos: at(b.pos),
            ..b.clone()
        })
        .collect();
    base.sort_by_key(|b| (b.pos.y, b.pos.z, b.pos.x));
    let moved_entities: Vec<nucleation::Entity> = entities
        .iter()
        .map(|e| {
            let mut e = e.clone();
            e.position = (
                e.position.0 + f64::from(by.x),
                e.position.1 + f64::from(by.y),
                e.position.2 + f64::from(by.z),
            );
            e
        })
        .collect();
    let acts: Vec<Activation> = activations(blocks, starting_sequence, max_ticks)?
        .iter()
        .map(|a| a.translated(by))
        .collect();
    let _session = engine.session()?;
    let run = |extra: &[Block], act: &Activation| -> anyhow::Result<Trial> {
        let mut world = base.clone();
        world.extend_from_slice(extra);
        engine.check_dimensions(crate::schematic::occupied_bounds(&world)?.1)?;
        act.run(engine, &world, &moved_entities, max_ticks, false)
    };
    // Driver: the first activation that flies with this mode's shift when unwalled.
    let driver = acts
        .par_iter()
        .map(|a| run(&[], a).ok().filter(|t| t.status == 1 && t.shift == shift))
        .collect::<Vec<_>>()
        .into_iter()
        .zip(&acts)
        .find_map(|(t, a)| t.map(|_| a));
    let Some(driver) = driver else {
        return Ok((None, None));
    };

    let coord = |p: Pos, i: usize| p.components()[i];
    let make = |a: i32, p: i32, q: i32| {
        let mut c = [0; 3];
        (c[axis], c[u], c[v]) = (a, p, q);
        Pos::new(c[0], c[1], c[2])
    };
    let front = base
        .iter()
        .map(|b| coord(b.pos, axis))
        .reduce(|a, b| if d > 0 { a.max(b) } else { a.min(b) })
        .unwrap();
    // Footprint: perpendicular projection of every block plus its four neighbours (slime / honey reach).
    let mut footprint = BTreeSet::new();
    for b in &base {
        let (p, q) = (coord(b.pos, u), coord(b.pos, v));
        footprint.extend([(p, q), (p + 1, q), (p - 1, q), (p, q + 1), (p, q - 1)]);
    }

    // is_self_returning: full wall plane over the footprint with a 2-cell margin.
    let (p0, p1) = (footprint.iter().map(|c| c.0).min().unwrap(), footprint.iter().map(|c| c.0).max().unwrap());
    let (q0, q1) = (footprint.iter().map(|c| c.1).min().unwrap(), footprint.iter().map(|c| c.1).max().unwrap());
    let (mut returned, mut conclusive) = (false, true);
    for k in [s, 2 * s] {
        let plane: Vec<Block> = (p0 - 2..=p1 + 2)
            .flat_map(|p| (q0 - 2..=q1 + 2).map(move |q| (p, q)))
            .map(|(p, q)| wall(make(front + d * k, p, q)))
            .collect();
        match classify(run(&plane, driver), shift) {
            Outcome::Reversed => returned = true,
            Outcome::Dead | Outcome::LoopsInPlace => {}
            _ => conclusive = false,
        }
    }
    let self_returning = if returned {
        Some(true)
    } else {
        conclusive.then_some(false)
    };

    // is_active: one wall block at a time; only the "everything dies" proof is available.
    let cells: Vec<(i32, i32, i32)> = footprint
        .iter()
        .flat_map(|&(p, q)| {
            let mut ks = vec![1, s];
            ks.dedup();
            ks.into_iter().map(move |k| (k, p, q))
        })
        .collect();
    let outcomes: Vec<(Pos, Outcome)> = cells
        .par_iter()
        .map(|&(k, p, q)| {
            let pos = make(front + d * k, p, q);
            (pos, classify(run(&[wall(pos)], driver), shift))
        })
        .collect();
    let dead: BTreeSet<Pos> = outcomes
        .iter()
        .filter(|(_, o)| *o == Outcome::Dead)
        .map(|(p, _)| *p)
        .collect();
    let loops = outcomes.iter().any(|(_, o)| *o == Outcome::LoopsInPlace);
    let watched = base
        .iter()
        .filter(|b| b.name.ends_with("observer"))
        .filter_map(|b| {
            let f = direction(b.properties.get("facing")?).ok()?;
            Some(Pos::new(b.pos.x + f.x, b.pos.y + f.y, b.pos.z + f.z))
        })
        .collect::<BTreeSet<_>>();
    let active = (!loops && !dead.is_empty() && dead.is_disjoint(&watched)).then_some(false);
    Ok((active, self_returning))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn wall_behavior_runs_on_the_two_way_fixture() -> anyhow::Result<()> {
        let (_, mut schematic) =
            crate::schematic::decode(include_bytes!("../../../schemas/test_engine_2.schematic"))?;
        schematic.convert_to_canonical();
        let mut blocks = crate::schematic::normalized_blocks(&schematic)?;
        crate::schematic::rebase(&mut blocks)?;
        for engine in [Engine::Mc115CoreTnt, Engine::Mc263CoreTnt, Engine::Upstream] {
            let modes = crate::simulation::classify_world(engine, &blocks, &[], 600, &[])?;
            let result = wall_behavior(engine, &blocks, &[], &modes, 600, &[]);
            println!("{engine}: modes {} -> (is_active, is_self_returning) = {result:?}", modes.len());
        }
        Ok(())
    }
}
