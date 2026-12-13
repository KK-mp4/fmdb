//! Static lightning/snow-proofing. A strike puts fire on the air cell above the top block of a random column (plus up to 4
//! more fires in the 3x3x3 box around it); snow lands on exactly that cell. Both only change what a neighbour sees, so a machine
//! is exposed when
//! - an observer watches (`pos + facing`) a cell such a fire can appear in and survive in (support below, or a flammable
//!   neighbour), or
//! - it contains a block fire can burn (planks, wool, TNT, target, ...) or a lightning rod.
//!
//! This is a snapshot analysis of the machine as stored: columns and support are read from the initial block set, not from
//! every state of the flying cycle, and pistons receiving a block update from the fire are not considered.
use fmdb_core::{transform::direction, Block, Pos};
use std::collections::{BTreeMap, HashSet};

const WOODS: [&str; 9] = [
    "oak", "spruce", "birch", "jungle", "acacia", "dark_oak", "mangrove", "cherry", "pale_oak",
];
const WOOD_PARTS: [&str; 9] = [
    "planks", "slab", "stairs", "fence", "fence_gate", "log", "wood", "leaves", "button",
];
const FLAMMABLE: [&str; 6] = ["target", "tnt", "hay_block", "coal_block", "bookshelf", "scaffolding"];

fn flammable(name: &str) -> bool {
    let name = name.strip_prefix("minecraft:").unwrap_or(name);
    let name = name.strip_prefix("stripped_").unwrap_or(name);
    FLAMMABLE.contains(&name)
        || name == "bamboo"
        || name.ends_with("_wool")
        || name.ends_with("_carpet")
        || WOODS.iter().any(|wood| {
            name.strip_prefix(wood)
                .and_then(|rest| rest.strip_prefix('_'))
                .is_some_and(|part| WOOD_PARTS.contains(&part) && part != "button")
        })
}

/// `Some(false)` when lightning-lit fire or snow can reach the machine, `Some(true)` when the analysis finds nothing.
pub(crate) fn lightning_proof(blocks: &[Block]) -> Option<bool> {
    if blocks
        .iter()
        .any(|b| flammable(&b.name) || b.name == "minecraft:lightning_rod")
    {
        return Some(false);
    }
    let cells: HashSet<(i32, i32, i32)> = blocks.iter().map(|b| (b.pos.x, b.pos.y, b.pos.z)).collect();
    let mut tops = BTreeMap::<(i32, i32), i32>::new();
    for b in blocks {
        let top = tops.entry((b.pos.x, b.pos.z)).or_insert(b.pos.y);
        *top = (*top).max(b.pos.y);
    }
    let fire_can_burn_at = |(x, y, z): (i32, i32, i32)| {
        !cells.contains(&(x, y, z))
            && (cells.contains(&(x, y - 1, z))
                || [(1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, 0, 1), (0, 0, -1)]
                    .iter()
                    .any(|(dx, dy, dz)| {
                        blocks
                            .iter()
                            .any(|b| b.pos == Pos::new(x + dx, y + dy, z + dz) && flammable(&b.name))
                    }))
    };
    let reachable = |(x, y, z): (i32, i32, i32)| {
        (-1..=1).any(|dx| {
            (-1..=1).any(|dz| {
                tops.get(&(x + dx, z + dz))
                    .is_some_and(|&top| (y - (top + 1)).abs() <= 1)
            })
        })
    };
    let exposed = blocks.iter().any(|b| {
        b.name == "minecraft:observer" && {
            let Ok(face) = direction(b.properties.get("facing").map_or("north", String::as_str)) else {
                return true;
            };
            let watched = (b.pos.x + face.x, b.pos.y + face.y, b.pos.z + face.z);
            reachable(watched) && fire_can_burn_at(watched)
        }
    });
    Some(!exposed)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn block(x: i32, y: i32, z: i32, name: &str, facing: Option<&str>) -> Block {
        Block {
            pos: Pos::new(x, y, z),
            name: format!("minecraft:{name}"),
            properties: facing.map(|f| ("facing".to_string(), f.to_string())).into_iter().collect(),
        }
    }

    #[test]
    fn observer_watching_exposed_air_is_not_proof() {
        // observer on top of a slime block, watching the air above it
        let open = [block(0, 0, 0, "slime_block", None), block(0, 1, 0, "observer", Some("up"))];
        assert_eq!(lightning_proof(&open), Some(false));
        // observer watching a slime block can never see fire
        let shielded = [block(0, 0, 0, "slime_block", None), block(0, 1, 0, "observer", Some("down"))];
        assert_eq!(lightning_proof(&shielded), Some(true));
    }

    #[test]
    fn flammable_blocks_are_not_proof() {
        assert_eq!(lightning_proof(&[block(0, 0, 0, "oak_planks", None)]), Some(false));
        assert_eq!(lightning_proof(&[block(0, 0, 0, "target", None)]), Some(false));
        assert_eq!(lightning_proof(&[block(0, 0, 0, "obsidian", None)]), Some(true));
    }
}
