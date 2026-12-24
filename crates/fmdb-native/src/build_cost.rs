use crate::schematic::is_glazed_terracotta;
use fmdb_core::PaletteEntry;
use nucleation::UniversalSchematic;

// Store prices in sixths of a point to keep planks and detector rails exact.
const POINT: u64 = 6;
const COBBLESTONE: u64 = POINT;
const STONE: u64 = POINT;
const SAND: u64 = POINT;
const LOG: u64 = 2 * POINT;
const PLANK: u64 = LOG / 4;
const REDSTONE_DUST: u64 = 2 * POINT;
const ORANGE_TERRACOTTA: u64 = 4 * POINT;
const IRON_INGOT: u64 = 3 * POINT;
const HONEY_BOTTLE: u64 = 4 * POINT;
const SLIMEBALL: u64 = 4 * POINT;
const NETHER_QUARTZ: u64 = 5 * POINT;
const GLOWSTONE: u64 = 5 * POINT;

const PISTON: u64 = 4 * COBBLESTONE + 3 * PLANK + IRON_INGOT + REDSTONE_DUST;
const STONE_PRESSURE_PLATE: u64 = 2 * STONE;
const IRON_BLOCK: u64 = 9 * IRON_INGOT;
const WOODEN_TRAPDOOR: u64 = 6 * PLANK / 2;
const MINECART: u64 = 5 * IRON_INGOT;

fn block_cost(name: &str) -> Option<u64> {
    Some(match name {
        "minecraft:cobblestone"
        | "minecraft:cobblestone_wall"
        | "minecraft:stone"
        | "minecraft:glass" => COBBLESTONE,
        "minecraft:sand" => SAND,
        // The archive normalizes all trapdoors to iron.
        "minecraft:iron_trapdoor" => WOODEN_TRAPDOOR,
        "minecraft:detector_rail" => (6 * IRON_INGOT + STONE_PRESSURE_PLATE + REDSTONE_DUST) / 6,
        "minecraft:note_block" => 8 * PLANK + REDSTONE_DUST,
        "minecraft:piston" => PISTON,
        "minecraft:piston_head" => 0,
        "minecraft:redstone_lamp" => 4 * REDSTONE_DUST + GLOWSTONE,
        "minecraft:observer" => 6 * COBBLESTONE + 2 * REDSTONE_DUST + NETHER_QUARTZ,
        "minecraft:honey_block" => 4 * HONEY_BOTTLE,
        "minecraft:sticky_piston" => PISTON + SLIMEBALL,
        "minecraft:redstone_block" => 9 * REDSTONE_DUST,
        "minecraft:slime_block" => 9 * SLIMEBALL,
        "minecraft:anvil" => 3 * IRON_BLOCK + 4 * IRON_INGOT,
        name if is_glazed_terracotta(name) => ORANGE_TERRACOTTA,
        _ => return None,
    })
}

pub(crate) fn points(palette: &[PaletteEntry], schematic: &UniversalSchematic) -> Option<f64> {
    let blocks = palette.iter().try_fold(0, |total, entry| {
        Some(total + u64::from(entry.count) * block_cost(&entry.block)?)
    })?;
    let total = schematic
        .get_all_regions()
        .values()
        .flat_map(|region| &region.entities)
        .try_fold(blocks, |total, entity| match entity.id.as_str() {
            "minecraft:minecart" => Some(total + MINECART),
            _ => None,
        })?;
    Some(total as f64 / POINT as f64)
}

#[cfg(test)]
mod tests {
    use super::*;
    use nucleation::Entity;

    #[test]
    fn prices_equivalent_materials_and_recipe_yields() {
        for (name, sixths) in [
            ("cobblestone", 6),
            ("stone", 6),
            ("glass", 6),
            ("iron_trapdoor", 9),
            ("cyan_glazed_terracotta", 24),
            ("orange_glazed_terracotta", 24),
            ("detector_rail", 22),
            ("piston", 63),
            ("redstone_lamp", 78),
            ("observer", 90),
            ("piston_head", 0),
            ("sticky_piston", 87),
            ("slime_block", 216),
            ("anvil", 558),
        ] {
            assert_eq!(block_cost(&format!("minecraft:{name}")), Some(sixths));
        }
    }

    #[test]
    fn totals_saved_placements_and_requires_a_price_for_each() {
        let mut schematic = UniversalSchematic::new("Rail machine".into());
        let mut palette = vec![PaletteEntry {
            block: "minecraft:detector_rail".into(),
            count: 2,
        }];
        schematic.add_entity(Entity::new("minecraft:minecart".into(), (0.5, 1., 0.5)));
        assert_eq!(points(&palette, &schematic), Some(134. / 6.));

        palette[0].block = "minecraft:obsidian".into();
        assert_eq!(points(&palette, &schematic), None);

        schematic.add_entity(Entity::new("minecraft:tnt".into(), (1.5, 1., 0.5)));
        assert_eq!(points(&[], &schematic), None);
    }
}
