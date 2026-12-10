use anyhow::Result;
use fmdb_core::{Block, Pos};
use fmdb_native::{engine::Engine, schematic, stats};

fn sample() -> Result<Vec<Block>> {
    let (_, mut schematic) =
        schematic::decode(include_bytes!("../../../schemas/test_engine_2.schematic"))?;
    schematic.convert_to_canonical();
    schematic::normalized_blocks(&schematic)
}

#[test]
fn every_engine_reproduces_the_two_way_fixture_through_the_shared_api() -> Result<()> {
    let blocks = sample()?;
    let observers: Vec<_> = blocks
        .iter()
        .filter(|b| b.name == "minecraft:observer")
        .collect();
    assert_eq!(observers.len(), 2);
    for engine in Engine::ALL {
        assert_eq!(engine.model()?["id"], engine.id());
        for (i, observer) in observers.iter().enumerate() {
            let result = engine.trial(&blocks, observer.pos, 600, false)?;
            assert_eq!(result.status, 1, "{engine}: {result:?}");
            assert_eq!(result.period, 10, "{engine}");
            assert_eq!(
                result.shift,
                Pos::new(if i == 0 { 1 } else { -1 }, 0, 0),
                "{engine}"
            );
            assert_eq!(result.minimal_push_limit, 3, "{engine}");
            assert!(result.pinhole_size > 0);
            // Run after the opposite direction too: global native state must reset between calls.
            assert_eq!(
                engine.trial(&blocks, observer.pos, 600, false)?,
                result,
                "{engine}"
            );
        }
    }
    Ok(())
}

#[test]
fn activation_measurements_are_repeatable_and_failures_are_diagnostics() -> Result<()> {
    let blocks = sample()?;
    for engine in Engine::ALL {
        let first = stats::measure(engine, &blocks, 600)?;
        assert_eq!(first.modes.len(), 2, "{engine}: {first:?}");
        assert_eq!(first, stats::measure(engine, &blocks, 600)?, "{engine}");
        // Failure to complete a trial must not become an invented movement mode.
        let exhausted = stats::measure(engine, &blocks, 1)?;
        assert!(exhausted.modes.is_empty(), "{engine}: {exhausted:?}");
        assert!(!exhausted.errors.is_empty(), "{engine}: {exhausted:?}");
    }
    Ok(())
}

#[test]
fn engine_ids_accept_legacy_cli_aliases() -> Result<()> {
    for (id, old) in [
        ("xcom-1.12.2", "upstream"),
        ("dryhb-1.12.2", "MC1.12/Core_tnt"),
        ("dryhb-26.3", "MC26.3/Core_tnt"),
    ] {
        assert_eq!(id.parse::<Engine>()?, old.parse::<Engine>()?);
    }
    Ok(())
}
