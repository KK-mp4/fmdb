//! Compare startup pulses on a selected cell without importing or changing the database.
//! cargo run -p fmdb-native --example starting_probe -- <file> [x y z] [max_ticks]
use anyhow::{Context, Result};
use fmdb_native::{engine::Engine, import::Metadata, schematic, starting_sequence::StartingStep};

fn main() -> Result<()> {
    let mut args = std::env::args().skip(1);
    let path = std::path::PathBuf::from(args.next().context("expected a schematic path")?);
    let pos = [args.next(), args.next(), args.next()].map(|v| v.and_then(|s| s.parse().ok()));
    let pos = [
        pos[0].unwrap_or(1),
        pos[1].unwrap_or(1),
        pos[2].unwrap_or(0),
    ];
    let max_ticks = args.next().and_then(|s| s.parse().ok()).unwrap_or(600);
    let (_, mut source) = schematic::decode(&std::fs::read(&path)?)?;
    source.convert_to_canonical();
    let blocks = schematic::normalized_blocks(&source)?;
    println!(
        "{} blocks, target {pos:?}: {:?}",
        blocks.len(),
        blocks.iter().find(|b| b.pos.components() == pos)
    );
    if std::env::var_os("PRINT_BLOCKS").is_some() {
        println!("{}", serde_json::to_string_pretty(&blocks)?);
    }
    let mut sequences = vec![("update".into(), vec![StartingStep::Update { tick: 0, pos }])];
    if let Ok(bytes) = std::fs::read(path.with_extension("json")) {
        let metadata: Metadata = serde_json::from_slice(&bytes)?;
        for (index, steps) in metadata.starting_sequence.into_iter().enumerate() {
            sequences.push((format!("sidecar #{}", index + 1), steps));
        }
    }
    for duration in 0..=4 {
        sequences.push((
            format!("power {duration} gt"),
            vec![StartingStep::Power {
                tick: 0,
                pos,
                duration,
            }],
        ));
    }
    for (name, sequence) in sequences {
        println!("{name}:");
        for engine in Engine::ALL {
            let result = engine.trial_starting_sequence(&blocks, &[], &sequence, max_ticks);
            println!("  {engine}: {result:?}");
        }
    }
    Ok(())
}
