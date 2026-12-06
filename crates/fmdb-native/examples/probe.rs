//! Diagnostic for physical activation semantics. No database writes.
use anyhow::Result;
use fmdb_native::{schematic, simulation};
fn main() -> Result<()> {
    let path = std::env::args_os()
        .nth(1)
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| fmdb_native::project_root().join("schemas/test_engine_2.schematic"));
    let (_, mut schematic) = schematic::decode(&std::fs::read(path)?)?;
    schematic.convert_to_canonical();
    let blocks = schematic::normalized_blocks(&schematic)?;
    for b in &blocks {
        if [
            "minecraft:piston",
            "minecraft:sticky_piston",
            "minecraft:observer",
        ]
        .contains(&b.name.as_str())
        {
            for pulse in [false, true] {
                if pulse && b.name == "minecraft:observer" {
                    continue;
                }
                println!(
                    "{:?} {} {:?}, power pulse {pulse}: {:?}",
                    b.pos,
                    b.name,
                    b.properties,
                    simulation::trial_activation(&blocks, b.pos, 6000, pulse)
                );
            }
        }
    }
    println!("classification: {:?}", simulation::classify(&blocks, 6000));
    Ok(())
}
