use crate::{
    engine::{Engine, Unavailable},
    schematic,
    simulation::{self, pinhole_size, Classification},
    starting_sequence::{Activation, StartingStep},
    stats,
};
use anyhow::Result;
use fmdb_core::{transform::direction, AssumedMcjeVersionSupport, Block, MovementMode, Pos};
use nucleation::{formats::snapshot::to_snapshot, Entity};
use rayon::prelude::*;
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;

#[derive(Debug, Serialize, Deserialize, PartialEq)]
pub struct Report {
    pub simulation_engine: String,
    pub starting_sequence: Vec<Vec<StartingStep>>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub variant: Option<Variant>,
}

#[derive(Debug, Serialize, Deserialize, PartialEq)]
pub struct Variant {
    pub block_count: usize,
    pub dimensions: [u32; 3],
    pub build_cost: Option<f64>,
    #[serde(default)]
    pub sticky_piston_swaps: usize,
    /// The opening for each movement mode in catalog order.
    pub pinhole_sizes: Vec<u32>,
    pub starting_sequence: Vec<Vec<StartingStep>>,
}

pub struct Optimization {
    pub report: Report,
    pub ir: Option<Vec<u8>>,
}

struct Replay<'a> {
    engine: Engine,
    modes: &'a [MovementMode],
    entities: &'a [Entity],
    tick_budgets: &'a [u32],
}

impl Replay<'_> {
    fn preserves_modes(&self, blocks: &[Block], activations: &[Activation]) -> Result<bool> {
        let Ok((_, dimensions)) = schematic::occupied_bounds(blocks) else {
            return Ok(false);
        };
        if self.engine.check_dimensions(dimensions).is_err() {
            return Ok(false);
        }
        for ((activation, mode), &max_ticks) in
            activations.iter().zip(self.modes).zip(self.tick_budgets)
        {
            match activation.run(self.engine, blocks, self.entities, max_ticks, false) {
                Ok(result)
                    if result.status == 1
                        && result.shift == Pos::new(mode.x, mode.y, mode.z)
                        && Some(result.period) == mode.cycle_gt.as_u32() => {}
                Err(error) if error.is::<Unavailable>() => return Err(error),
                _ => return Ok(false),
            }
        }
        Ok(true)
    }
}

pub(crate) fn optimize(
    engine: Engine,
    version: AssumedMcjeVersionSupport,
    classification: &Classification,
    original: &[Block],
    entities: &[Entity],
    max_ticks: u32,
    required_engines: &[String],
    enabled: bool,
) -> Result<Optimization> {
    let starting_sequence = &classification.starting_sequence;
    let mut result = Optimization {
        report: Report {
            simulation_engine: engine.id().into(),
            starting_sequence: starting_sequence.clone(),
            variant: None,
        },
        ir: None,
    };
    if !enabled {
        return Ok(result);
    }
    let _session = engine.session()?;
    // Give each candidate one extra cycle to settle past the original proof tick.
    // Broken candidates can otherwise drift without repeating until the full budget.
    let candidate_budgets: Vec<_> = classification
        .startup_ticks
        .iter()
        .zip(&classification.modes)
        .map(|(ticks, mode)| {
            ticks
                .saturating_add(mode.cycle_gt.as_u32().unwrap())
                .min(max_ticks)
        })
        .collect();
    let replay = Replay {
        engine,
        modes: &classification.modes,
        entities,
        tick_budgets: &candidate_budgets,
    };
    let activations =
        crate::starting_sequence::activations(original, starting_sequence, max_ticks)?;
    let works = |blocks: &[Block]| replay.preserves_modes(blocks, &activations);

    let mut blocks = original.to_vec();
    simplify_layout(&mut blocks, replay.modes, &works)?;

    // Further edits must preserve the original's published flight support.
    let preserves_support = |candidate: &[Block]| {
        if !works(candidate)? {
            return Ok(false);
        }
        let mut candidate = candidate.to_vec();
        let mut starts = starting_sequence.clone();
        let mut entities = entities.to_vec();
        if rebase_layout(&mut candidate, &mut starts, &mut entities).is_err() {
            return Ok(false);
        }
        let modes = match simulation::classify_machine(
            version,
            engine,
            Some(engine),
            &candidate,
            &entities,
            max_ticks,
            &starts,
        ) {
            Ok((_, found)) => found.modes,
            Err(error) if error.is::<Unavailable>() => return Err(error),
            Err(_) => return Ok(false),
        };
        if modes.len() != replay.modes.len()
            || modes.iter().zip(replay.modes).any(|(new, old)| {
                (new.x, new.y, new.z, &new.cycle_gt) != (old.x, old.y, old.z, &old.cycle_gt)
                    || new.transformation_mask & old.transformation_mask != old.transformation_mask
            })
        {
            return Ok(false);
        }
        let verification = stats::verify(
            version,
            engine,
            &candidate,
            &entities,
            &modes,
            max_ticks,
            &BTreeMap::new(),
            &starts,
        )?;
        Ok(required_engines.iter().all(|engine| {
            verification
                .verified
                .get("movement_modes")
                .is_some_and(|engines| engines.contains(engine))
        }))
    };
    let sticky_piston_swaps =
        simplify_after_piston_changes(&mut blocks, replay.modes, &preserves_support)?;
    if blocks == original {
        return Ok(result);
    }

    let mut starting_sequence = starting_sequence.clone();
    let mut entities = entities.to_vec();
    let Ok(dimensions) = rebase_layout(&mut blocks, &mut starting_sequence, &mut entities) else {
        return Ok(result);
    };
    let Ok(activations) =
        crate::starting_sequence::activations(&blocks, &starting_sequence, max_ticks)
    else {
        return Ok(result);
    };
    let full_budgets = vec![max_ticks; replay.modes.len()];
    let replay = Replay {
        entities: &entities,
        tick_budgets: &full_budgets,
        ..replay
    };
    if !replay.preserves_modes(&blocks, &activations)? {
        return Ok(result);
    }

    let name = fmdb_core::machine_name(&classification.modes);
    let mut schematic = schematic::to_schematic(&blocks, &format!("{name} (optimized)"));
    for entity in entities {
        schematic.add_entity(entity);
    }
    result.ir = Some(to_snapshot(&schematic)?);
    result.report.variant = Some(Variant {
        block_count: blocks.len(),
        dimensions,
        build_cost: crate::build_cost::points(&schematic::palette(&blocks), &schematic),
        sticky_piston_swaps,
        pinhole_sizes: openings(&blocks, &classification.modes)?,
        starting_sequence,
    });
    Ok(result)
}

fn rebase_layout(
    blocks: &mut [Block],
    starting_sequence: &mut [Vec<StartingStep>],
    entities: &mut [Entity],
) -> Result<[u32; 3]> {
    let (origin, _) = schematic::occupied_bounds(blocks)?;
    let dimensions = schematic::rebase(blocks)?;
    for step in starting_sequence.iter_mut().flatten() {
        step.rebase(origin);
    }
    for entity in entities {
        entity.position.0 -= f64::from(origin.x);
        entity.position.1 -= f64::from(origin.y);
        entity.position.2 -= f64::from(origin.z);
    }
    Ok(dimensions)
}

fn simplify_layout(
    blocks: &mut Vec<Block>,
    modes: &[MovementMode],
    works: &(impl Fn(&[Block]) -> Result<bool> + Sync),
) -> Result<()> {
    remove_blocks(blocks, works)?;
    replace_blocks(
        blocks,
        |block| adhesive(&block.name),
        material("minecraft:stone"),
        works,
    )?;
    replace_blocks(
        blocks,
        |block| {
            adhesive(&block.name)
                || matches!(
                    block.name.as_str(),
                    "minecraft:stone" | "minecraft:cobblestone"
                )
        },
        material("minecraft:glass"),
        works,
    )?;
    rotate_pistons(blocks, modes, works)
}

fn simplify_after_piston_changes(
    blocks: &mut Vec<Block>,
    modes: &[MovementMode],
    works: &(impl Fn(&[Block]) -> Result<bool> + Sync),
) -> Result<usize> {
    let mut sticky_piston_swaps = 0;
    loop {
        let previous = blocks.clone();
        sticky_piston_swaps += replace_blocks(
            blocks,
            |block| block.name == "minecraft:sticky_piston",
            replace_sticky_piston,
            works,
        )?;
        simplify_layout(blocks, modes, works)?;
        if *blocks == previous {
            return Ok(sticky_piston_swaps);
        }
    }
}

fn material(name: &str) -> impl Fn(&mut [Block], usize) -> Result<()> + Sync + '_ {
    move |blocks, index| {
        blocks[index].name = name.into();
        blocks[index].properties.clear();
        Ok(())
    }
}

fn replace_sticky_piston(blocks: &mut [Block], index: usize) -> Result<()> {
    if let Some(head) = piston_head(blocks, &blocks[index])? {
        let block = blocks.iter_mut().find(|block| block.pos == head).unwrap();
        block.properties.insert("type".into(), "normal".into());
    }
    blocks[index].name = "minecraft:piston".into();
    Ok(())
}

fn adhesive(name: &str) -> bool {
    matches!(name, "minecraft:slime_block" | "minecraft:honey_block")
}

fn piston(block: &Block) -> bool {
    matches!(
        block.name.as_str(),
        "minecraft:piston" | "minecraft:sticky_piston"
    )
}

fn front(pos: Pos, facing: &str) -> Result<Pos> {
    let offset = direction(facing)?;
    Ok(Pos::new(
        pos.x + offset.x,
        pos.y + offset.y,
        pos.z + offset.z,
    ))
}

fn piston_head(blocks: &[Block], block: &Block) -> Result<Option<Pos>> {
    if !block
        .properties
        .get("extended")
        .is_some_and(|value| value == "true")
    {
        return Ok(None);
    }
    let head = front(block.pos, &block.properties["facing"])?;
    Ok(blocks
        .iter()
        .any(|b| b.pos == head && b.name == "minecraft:piston_head")
        .then_some(head))
}

fn remove_blocks(
    blocks: &mut Vec<Block>,
    works: &(impl Fn(&[Block]) -> Result<bool> + Sync),
) -> Result<()> {
    loop {
        let count = blocks.len();
        let mut index = 0;
        // Run independent edits in parallel and apply the first success in block order.
        while let Some((accepted, candidate)) = (index..blocks.len())
            .into_par_iter()
            .filter(|&i| blocks[i].name != "minecraft:piston_head")
            .find_map_first(|i| removal_candidate(blocks, i, works).transpose())
            .transpose()?
        {
            *blocks = candidate;
            index = accepted;
        }
        if blocks.len() == count {
            return Ok(());
        }
    }
}

fn removal_candidate(
    blocks: &[Block],
    index: usize,
    works: &impl Fn(&[Block]) -> Result<bool>,
) -> Result<Option<(usize, Vec<Block>)>> {
    let block = &blocks[index];
    // Treat a saved extended piston and its head as one placement.
    let head = if piston(block) {
        piston_head(blocks, block)?
    } else {
        None
    };
    let candidate: Vec<_> = blocks
        .iter()
        .filter(|b| b.pos != block.pos && Some(b.pos) != head)
        .cloned()
        .collect();
    Ok(works(&candidate)?.then_some((index, candidate)))
}

fn replace_blocks(
    blocks: &mut Vec<Block>,
    eligible: impl Fn(&Block) -> bool + Sync,
    replace: impl Fn(&mut [Block], usize) -> Result<()> + Sync,
    works: &(impl Fn(&[Block]) -> Result<bool> + Sync),
) -> Result<usize> {
    let mut replaced = 0;
    loop {
        let mut index = 0;
        while let Some((accepted, candidate)) = (index..blocks.len())
            .into_par_iter()
            .filter(|&i| eligible(&blocks[i]))
            .find_map_first(|i| {
                let mut candidate = blocks.clone();
                replace(&mut candidate, i)
                    .and_then(|()| works(&candidate))
                    .map(|valid| valid.then_some((i, candidate)))
                    .transpose()
            })
            .transpose()?
        {
            *blocks = candidate;
            replaced += 1;
            index = accepted + 1;
        }
        if index == 0 {
            return Ok(replaced);
        }
    }
}

fn openings(blocks: &[Block], modes: &[MovementMode]) -> Result<Vec<u32>> {
    modes
        .iter()
        .map(|m| pinhole_size(blocks, Pos::new(m.x, m.y, m.z)))
        .collect()
}

fn rotate_pistons(
    blocks: &mut Vec<Block>,
    modes: &[MovementMode],
    works: &impl Fn(&[Block]) -> Result<bool>,
) -> Result<()> {
    let positions: Vec<_> = blocks.iter().filter(|b| piston(b)).map(|b| b.pos).collect();
    let mut holes = openings(blocks, modes)?;
    let mut volume = schematic::occupied_bounds(blocks)?
        .1
        .into_iter()
        .product::<u64>();
    loop {
        let mut changed = false;
        for &pos in &positions {
            let index = blocks.iter().position(|b| b.pos == pos).unwrap();
            let facing = &blocks[index].properties["facing"];
            let axis = direction(facing)?
                .components()
                .iter()
                .position(|&n| n != 0)
                .unwrap();
            let head = piston_head(blocks, &blocks[index])?;
            for side in ["down", "up", "north", "south", "west", "east"] {
                if direction(side)?.components()[axis] != 0 {
                    continue;
                }
                let mut candidate = blocks.clone();
                candidate[index]
                    .properties
                    .insert("facing".into(), side.into());
                if let Some(head) = head {
                    let new_head = front(pos, side)?;
                    if candidate.iter().any(|b| b.pos == new_head) {
                        continue;
                    }
                    let block = candidate.iter_mut().find(|b| b.pos == head).unwrap();
                    block.pos = new_head;
                    block.properties.insert("facing".into(), side.into());
                    candidate.sort_by_key(|b| (b.pos.y, b.pos.z, b.pos.x));
                }
                let new_volume = schematic::occupied_bounds(&candidate)?
                    .1
                    .into_iter()
                    .product::<u64>();
                let new_holes = openings(&candidate, modes)?;
                if new_volume <= volume
                    && (new_volume < volume || new_holes != holes)
                    && new_holes.iter().zip(&holes).all(|(new, old)| new <= old)
                    && works(&candidate)?
                {
                    *blocks = candidate;
                    volume = new_volume;
                    holes = new_holes;
                    changed = true;
                    break;
                }
            }
        }
        if !changed {
            return Ok(());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rotation_can_enable_a_swap_and_the_swap_can_enable_a_removal() -> Result<()> {
        let piston_pos = Pos::new(0, 0, 1);
        let anchor_pos = Pos::new(2, 0, 1);
        let spare_pos = Pos::new(3, 0, 1);
        let block = |pos, name: &str, properties: &[(&str, &str)]| Block {
            pos,
            name: format!("minecraft:{name}"),
            properties: properties
                .iter()
                .map(|&(key, value)| (key.into(), value.into()))
                .collect(),
        };
        let mut blocks = vec![
            block(
                Pos::new(0, 0, 0),
                "piston_head",
                &[("facing", "north"), ("type", "sticky")],
            ),
            block(
                piston_pos,
                "sticky_piston",
                &[("facing", "north"), ("extended", "true")],
            ),
            block(anchor_pos, "obsidian", &[]),
            block(spare_pos, "obsidian", &[]),
        ];
        let modes = [MovementMode {
            x: 1,
            y: 0,
            z: 0,
            cycle_gt: 6.into(),
            transformation_mask: 1,
            pinhole_size: None,
            minimal_push_limit: None,
        }];
        let works = |candidate: &[Block]| {
            let Some(body) = candidate.iter().find(|block| block.pos == piston_pos) else {
                return Ok(false);
            };
            let needs_spare = body.name == "minecraft:sticky_piston";
            let facing = &body.properties["facing"];
            let anchor = candidate.iter().any(|block| block.pos == anchor_pos);
            let spare = candidate.iter().any(|block| block.pos == spare_pos);
            Ok(anchor
                && (facing == "east" || needs_spare && facing == "north")
                && (!needs_spare || spare)
                && schematic::normalize_blocks(candidate.to_vec()).is_ok())
        };

        assert!(works(&blocks)?);
        assert_eq!(
            simplify_after_piston_changes(&mut blocks, &modes, &works)?,
            1
        );
        assert!(works(&blocks)?);
        assert_eq!(blocks.len(), 3);
        let body = blocks.iter().find(|block| block.pos == piston_pos).unwrap();
        assert_eq!(body.name, "minecraft:piston");
        assert_eq!(body.properties["facing"], "east");
        assert_eq!(body.properties["extended"], "true");
        let head = blocks
            .iter()
            .find(|block| block.name == "minecraft:piston_head")
            .unwrap();
        assert_eq!(head.pos, Pos::new(1, 0, 1));
        assert_eq!(head.properties["type"], "normal");
        Ok(())
    }
}
