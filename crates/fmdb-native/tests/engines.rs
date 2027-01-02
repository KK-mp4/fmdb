use anyhow::Result;
use fmdb_core::AssumedMcjeVersionSupport as Version;
use fmdb_core::{Block, Pos};
use fmdb_native::{engine::Engine, schematic, stats};

fn sample() -> Result<Vec<Block>> {
    let (_, mut schematic) =
        schematic::decode(include_bytes!("../../../schemas/test_engine_2.schematic"))?;
    schematic.convert_to_canonical();
    schematic::normalized_blocks(&schematic)
}

fn observer_engines() -> [Engine; 4] {
    [
        Engine::Upstream,
        Engine::Mc112CoreTnt,
        Engine::Mc115CoreTnt,
        Engine::Mc263CoreTnt,
    ]
}

fn dryhb_engines() -> [Engine; 4] {
    [
        Engine::Mc18CoreTnt,
        Engine::Mc112CoreTnt,
        Engine::Mc115CoreTnt,
        Engine::Mc263CoreTnt,
    ]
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
    }
    for engine in observer_engines() {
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
fn every_engine_reproduces_a_1_8_slime_flying_machine() -> Result<()> {
    let (_, mut schematic) = schematic::decode(include_bytes!(
        "../../../catalog/1.8/unidirectional/Unidirectional Horizontal 1.667 blocks per s by ZipKrowd [FM-360].schematic"
    ))?;
    schematic.convert_to_canonical();
    let blocks = schematic::normalized_blocks(&schematic)?;
    let baseline = stats::measure(Engine::Upstream, &blocks, 600)?;
    assert!(!baseline.modes.is_empty(), "baseline: {baseline:?}");
    for engine in Engine::ALL {
        // Neither has slime blocks.
        if matches!(engine, Engine::Mcb173CoreRails | Engine::Mc15CoreTnt) {
            continue;
        }
        let measured = stats::measure(engine, &blocks, 600)?;
        assert_eq!(measured.modes, baseline.modes, "{engine}");
    }
    Ok(())
}

#[test]
fn engines_fit_the_catalog_block_limit() -> Result<()> {
    let trigger = Pos::new(0, 0, 0);
    let mut blocks: Vec<_> = (0..schematic::MAX_BLOCKS as i32)
        .map(|i| Block {
            pos: Pos::new(i % 32, i / 1024, i / 32 % 32),
            name: "minecraft:stone".into(),
            properties: Default::default(),
        })
        .collect();
    blocks[0].name = "minecraft:piston".into();
    for engine in Engine::ALL {
        let result = engine.trial(&blocks, trigger, 1, false)?;
        assert_eq!(result.status, 0, "{engine}: {result:?}");
    }
    let mut source = schematic::to_schematic(&blocks, "block limit");
    assert_eq!(schematic::extract(&source)?.len(), schematic::MAX_BLOCKS);

    blocks.push(Block {
        pos: Pos::new(32, 0, 0),
        ..blocks[1].clone()
    });
    for engine in [
        Engine::Mcb173CoreRails,
        Engine::Mc15CoreTnt,
        Engine::Mc18CoreTnt,
        Engine::Mc112CoreTnt,
    ] {
        let error = engine.trial(&blocks, trigger, 1, false).unwrap_err();
        assert!(format!("{error:#}").contains("too many input blocks"));
    }
    let error = Engine::Upstream
        .trial(&blocks, trigger, 1, false)
        .unwrap_err();
    assert!(format!("{error:#}").contains("invalid block count"));
    source.set_block(32, 0, 0, &nucleation::BlockState::new("minecraft:stone"));
    let error = schematic::extract(&source).unwrap_err();
    assert!(format!("{error:#}").contains("occupied block limit exceeded (32768)"));
    Ok(())
}

#[test]
fn activation_measurements_are_repeatable_and_failures_are_diagnostics() -> Result<()> {
    let blocks = sample()?;
    for engine in observer_engines() {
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

fn block(x: i32, y: i32, name: &str, properties: &[(&str, &str)]) -> Result<Block> {
    schematic::normalize(Block {
        pos: Pos::new(x, y, 0),
        name: format!("minecraft:{name}"),
        properties: properties
            .iter()
            .map(|&(k, v)| (k.into(), v.into()))
            .collect(),
    })
}

#[test]
fn old_engines_count_pushes_and_deliver_the_starting_pulse() -> Result<()> {
    let piston = block(0, 0, "sticky_piston", &[("facing", "east")])?;
    for engine in [Engine::Mcb173CoreRails, Engine::Mc15CoreTnt] {
        for (length, push) in [(1, 1), (12, 12), (13, 0)] {
            let mut blocks = vec![piston.clone()];
            for x in 1..=length {
                blocks.push(block(x, 0, "stone", &[])?);
            }
            let result = engine.trial(&blocks, piston.pos, 64, true)?;
            assert_eq!(result.status, 0, "{engine} / {length}: {result:?}");
            assert_eq!(result.minimal_push_limit, push, "{engine} / {length}");
        }
        let error = engine
            .trial(&[block(0, 0, "stone", &[])?], Pos::default(), 16, true)
            .unwrap_err();
        assert!(format!("{error:#}").contains("pistons only"), "{engine}");
    }
    Ok(())
}

#[test]
fn old_engines_reject_blocks_their_versions_lack() -> Result<()> {
    let piston = block(0, 0, "piston", &[("facing", "east")])?;
    let rejected = [
        (Engine::Mcb173CoreRails, "redstone_block"),
        (Engine::Mcb173CoreRails, "obsidian"),
        (Engine::Mcb173CoreRails, "tnt"),
        (Engine::Mcb173CoreRails, "activator_rail"),
        (Engine::Mcb173CoreRails, "slime_block"),
        (Engine::Mc15CoreTnt, "slime_block"),
        (Engine::Mc15CoreTnt, "observer"),
    ];
    for (engine, name) in rejected {
        let blocks = [piston.clone(), block(5, 0, name, &[])?];
        let error = engine.trial(&blocks, piston.pos, 16, false).unwrap_err();
        assert!(
            format!("{error:#}").contains("engine mapping"),
            "{engine} / {name}: {error:#}"
        );
    }
    for (engine, version) in [
        (Engine::Mcb173CoreRails, Version::Beta1_7),
        (Engine::Mc15CoreTnt, Version::V1_5),
    ] {
        assert!(engine.skip_reason(version, Engine::Upstream).is_none());
        assert!(engine
            .skip_reason(Version::V1_8, Engine::Upstream)
            .is_some());
    }
    assert!(Engine::Mcb173CoreRails
        .skip_reason(Version::V1_5, Engine::Upstream)
        .is_some());
    Ok(())
}

#[test]
fn old_engines_move_minecarts() -> Result<()> {
    use nucleation::Entity;
    let blocks = [
        block(0, 0, "piston", &[("facing", "east")])?,
        block(3, 0, "rail", &[("shape", "east_west")])?,
    ];
    let cart = Entity::new("minecraft:minecart".into(), (3.5, 0.0625, 0.5));
    for engine in [Engine::Mcb173CoreRails, Engine::Mc15CoreTnt] {
        let result =
            engine.trial_with_entities(&blocks, &[cart.clone()], blocks[0].pos, 200, false)?;
        assert_eq!(result.status, 0, "{engine}: {result:?}");
    }
    Ok(())
}

#[test]
fn engine_ids_accept_legacy_cli_aliases() -> Result<()> {
    for (id, old) in [
        ("xcom-1.12.2", "upstream"),
        ("dryhb-b1.7.3", "MCB1.7.3/Core_rails"),
        ("dryhb-b1.7.3", "dryhb-b1.7"),
        ("dryhb-1.5", "MC1.5/Core_tnt"),
        ("dryhb-1.8.9", "MC1.8/Core_tnt"),
        ("dryhb-1.8.9", "dryhb-1.8"),
        ("dryhb-1.12.2", "MC1.12/Core_tnt"),
        ("dryhb-1.15.2", "MC1.15/Core_tnt"),
        ("dryhb-1.15.2", "dryhb-1.15"),
        ("dryhb-26.3", "MC26.3/Core_tnt"),
    ] {
        assert_eq!(id.parse::<Engine>()?, old.parse::<Engine>()?);
    }
    Ok(())
}

#[test]
fn serial_and_parallel_classification_produce_identical_modes_and_masks() -> Result<()> {
    let mut blocks = sample()?;
    for modern in [false, true] {
        if modern {
            for block in &mut blocks {
                if block.name == "minecraft:slime_block" {
                    block.name = "minecraft:honey_block".into();
                }
            }
        }
        let classify = |jobs| -> Result<_> {
            rayon::ThreadPoolBuilder::new()
                .num_threads(jobs)
                .build()?
                .install(|| fmdb_native::simulation::classify(&blocks, 600))
        };
        assert_eq!(classify(1)?, classify(4)?);
    }
    Ok(())
}

#[test]
fn landing_damage_is_ignored_without_suppressing_explosions() -> Result<()> {
    use nucleation::{Entity, NbtValue};
    let blocks = vec![
        schematic::normalize(Block {
            pos: Pos::new(0, 0, 0),
            name: "minecraft:stone".into(),
            properties: Default::default(),
        })?,
        schematic::normalize(Block {
            pos: Pos::new(4, 1, 0),
            name: "minecraft:piston".into(),
            properties: Default::default(),
        })?,
    ];
    let mut entity = Entity::new("minecraft:falling_block".into(), (0.5, 5., 0.5));
    entity.nbt.insert(
        "BlockState".into(),
        NbtValue::Compound([("id".into(), NbtValue::String("minecraft:anvil".into()))].into()),
    );
    entity.nbt.insert("Time".into(), NbtValue::Int(1));
    for engine in dryhb_engines() {
        let result =
            engine.trial_with_entities(&blocks, &[entity.clone()], blocks[1].pos, 64, false)?;
        assert_eq!(
            result.status, 0,
            "{engine}: the anvil should land and settle"
        );
        let mut tnt = Entity::new("minecraft:tnt".into(), (0.5, 1., 0.5));
        tnt.nbt.insert("fuse".into(), NbtValue::Int(1));
        let error = engine
            .trial_with_entities(&blocks, &[tnt], blocks[1].pos, 16, false)
            .unwrap_err();
        assert!(error.to_string().contains("253"), "{engine}: {error:#}");
    }
    Ok(())
}

#[test]
fn version_and_mechanics_choose_the_admission_engine() -> Result<()> {
    let blocks = sample()?;
    for version in [
        Version::Beta1_7,
        Version::V1_5,
        Version::V1_8,
        Version::V1_11,
        Version::V1_12,
    ] {
        assert_eq!(
            Engine::for_machine(version, &blocks, false),
            Engine::Upstream
        );
        assert_eq!(
            Engine::for_machine(version, &blocks, true),
            Engine::Mc112CoreTnt
        );
        for name in ["tnt", "sand", "anvil", "chipped_anvil", "damaged_anvil"] {
            let block = Block {
                name: format!("minecraft:{name}"),
                pos: Pos::default(),
                properties: Default::default(),
            };
            assert_eq!(
                Engine::for_machine(version, &[block], false),
                Engine::Mc112CoreTnt
            );
        }
    }
    for version in [Version::V1_13, Version::V1_15] {
        for entities in [false, true] {
            assert_eq!(
                Engine::for_machine(version, &blocks, entities),
                Engine::Mc263CoreTnt
            );
        }
    }
    Ok(())
}

#[test]
fn dryhb_adapters_run_supported_blocks_and_entity_types() -> Result<()> {
    use nucleation::{Entity, NbtValue};
    let piston = schematic::normalize(Block {
        pos: Pos::new(0, 0, 0),
        name: "minecraft:piston".into(),
        properties: [("facing".into(), "east".into())].into(),
    })?;
    for engine in dryhb_engines() {
        for name in ["tnt", "sand", "anvil", "chipped_anvil", "damaged_anvil"] {
            let payload = schematic::normalize(Block {
                pos: Pos::new(5, 0, 0),
                name: format!("minecraft:{name}"),
                properties: Default::default(),
            })?;
            let result = engine.trial(&[piston.clone(), payload], piston.pos, 1, false);
            if let Err(error) = result {
                assert!(
                    error.to_string().contains("tick budget exhausted"),
                    "{engine} / {name}: {error:#}"
                );
            }
        }
        for kind in [
            "tnt",
            "falling_block",
            "minecart",
            "chest_minecart",
            "hopper_minecart",
            "furnace_minecart",
        ] {
            let mut entity = Entity::new(format!("minecraft:{kind}"), (3.5, 1., 0.5));
            if kind == "falling_block" {
                entity.nbt.insert(
                    "BlockState".into(),
                    NbtValue::Compound(
                        [("Name".into(), NbtValue::String("minecraft:sand".into()))].into(),
                    ),
                );
            }
            if kind == "chest_minecart" || kind == "hopper_minecart" {
                entity.nbt.insert(
                    "Items".into(),
                    NbtValue::List(vec![NbtValue::Compound(
                        [
                            ("Slot".into(), NbtValue::Byte(0)),
                            ("id".into(), NbtValue::String("minecraft:stone".into())),
                            ("count".into(), NbtValue::Int(7)),
                        ]
                        .into(),
                    )]),
                );
            }
            if kind == "furnace_minecart" {
                entity.nbt.insert("Fuel".into(), NbtValue::Short(100));
                entity.nbt.insert("PushX".into(), NbtValue::Double(1.));
            }
            let error = engine
                .trial_with_entities(&[piston.clone()], &[entity], piston.pos, 1, false)
                .unwrap_err();
            assert!(
                error.to_string().contains("tick budget exhausted"),
                "{engine} / {kind}: {error:#}"
            );
        }
    }
    Ok(())
}
