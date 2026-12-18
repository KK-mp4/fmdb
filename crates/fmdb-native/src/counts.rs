use fmdb_core::PaletteEntry;
use nucleation::UniversalSchematic;

/// The piston body already accounts for its extended head.
pub fn block_count(palette: &[PaletteEntry]) -> u32 {
    palette
        .iter()
        .filter(|entry| entry.block != "minecraft:piston_head")
        .map(|entry| entry.count)
        .sum()
}

pub fn entity_count(schematic: &UniversalSchematic) -> usize {
    schematic
        .get_all_regions()
        .values()
        .map(|region| region.entities.len())
        .sum()
}
