//! Run one schematic on several engines and print each result as (status, start, period, shift, minimal push limit). No database writes.
//! `cargo run --example engines_probe -- <file> [maxTicks] [engine ...]` (default: every engine in `Engine::ALL`).
//! Both C engines are compiled by `build.rs` (clang-cl on Windows/MSVC, GCC/Clang elsewhere).
use anyhow::Result;
use fmdb_native::{engine::Engine, schematic};
fn main() -> Result<()> {
    let mut args = std::env::args().skip(1);
    let path = args
        .next()
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| fmdb_native::project_root().join("schemas/test_engine_2.schematic"));
    let max: u32 = args.next().and_then(|s| s.parse().ok()).unwrap_or(600);
    let mut engines = args
        .map(|s| s.parse::<Engine>())
        .collect::<Result<Vec<_>>>()?;
    if engines.is_empty() {
        engines = Engine::ALL.to_vec();
    }
    let (_, mut s) = schematic::decode(&std::fs::read(path)?)?;
    s.convert_to_canonical();
    let blocks = schematic::normalized_blocks(&s)?;
    for b in blocks.iter().filter(|b| {
        [
            "minecraft:piston",
            "minecraft:sticky_piston",
            "minecraft:observer",
        ]
        .contains(&b.name.as_str())
    }) {
        println!("{:?} {}", b.pos, b.name);
        for e in &engines {
            let pulse = std::env::var("PULSE").is_ok();
            let r = e
                .trial(&blocks, b.pos, max, pulse)
                .map(|t| {
                    (
                        t.status,
                        t.start,
                        t.period,
                        t.shift.components(),
                        t.minimal_push_limit,
                    )
                })
                .map_err(|e| e.to_string());
            println!("  {:<16}{r:?}", e.id());
        }
    }
    Ok(())
}
