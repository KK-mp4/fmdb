use anyhow::Result;
use fmdb_core::{Block, CycleTicks, Pos};
use fmdb_native::{
    archive::Archive, engine::Engine, import, schematic, starting_sequence::StartingStep,
};

fn blocks(bytes: &[u8]) -> Result<Vec<Block>> {
    let (_, mut source) = schematic::decode(bytes)?;
    source.convert_to_canonical();
    schematic::normalized_blocks(&source)
}

fn dual_observer() -> &'static [u8] {
    include_bytes!("../../../tests/fixtures/startup/dual-observer.litematic")
}

fn simultaneous() -> Vec<StartingStep> {
    vec![
        StartingStep::Update {
            tick: 0,
            pos: [3, 1, 1],
        },
        StartingStep::Update {
            tick: 0,
            pos: [4, 1, 1],
        },
    ]
}

#[test]
fn simultaneous_observers_start_the_supplied_machine() -> Result<()> {
    let blocks = blocks(dual_observer())?;
    let engine = Engine::Mc263CoreTnt;
    for pos in [Pos::new(3, 1, 1), Pos::new(4, 1, 1)] {
        assert_ne!(engine.trial(&blocks, pos, 600, false)?.status, 1);
    }
    let result = engine.trial_starting_sequence(&blocks, &[], &simultaneous(), 600)?;
    assert_eq!(result.status, 1);
    assert_eq!(result.shift, Pos::new(0, 0, 3));
    assert_eq!(result.period, 13);
    assert_eq!(result.minimal_push_limit, 12);
    Ok(())
}

#[test]
fn zero_tick_pulse_starts_the_complete_five_block_per_second_engine() -> Result<()> {
    let blocks = blocks(include_bytes!(
        "../../../tests/fixtures/startup/zero-tick-engine.litematic"
    ))?;
    assert_eq!(blocks.len(), 40);
    for engine in [
        Engine::Upstream,
        Engine::Mc112CoreTnt,
        Engine::Mc115CoreTnt,
        Engine::Mc263CoreTnt,
    ] {
        let positive = [StartingStep::Power {
            tick: 0,
            pos: [1, 1, 0],
            duration: 1,
        }];
        assert_eq!(
            engine
                .trial_starting_sequence(&blocks, &[], &positive, 100)?
                .status,
            0,
            "{engine}"
        );
        for tick in [0, 7] {
            let zero = [StartingStep::Power {
                tick,
                pos: [1, 1, 0],
                duration: 0,
            }];
            let result = engine.trial_starting_sequence(&blocks, &[], &zero, 100)?;
            assert_eq!(result.status, 1, "{engine}: {result:?}");
            assert_eq!(result.shift, Pos::new(0, 0, 3), "{engine}");
            assert_eq!(result.period, 12, "{engine}");
            assert_eq!(result.minimal_push_limit, 12, "{engine}");
            assert_eq!(result.pinhole_size, 33, "{engine}");
            assert!(result.start >= tick, "{engine}");
        }
    }
    Ok(())
}

#[test]
fn zero_tick_pulse_executes_piston_events_before_removing_power() -> Result<()> {
    let piston = schematic::normalize(Block {
        pos: Pos::default(),
        name: "minecraft:sticky_piston".into(),
        properties: [("facing".into(), "east".into())].into(),
    })?;
    let stone = schematic::normalize(Block {
        pos: Pos::new(1, 0, 0),
        name: "minecraft:stone".into(),
        properties: Default::default(),
    })?;
    let zero = [StartingStep::Power {
        tick: 0,
        pos: [0, 0, 0],
        duration: 0,
    }];
    for engine in Engine::ALL {
        let result =
            engine.trial_starting_sequence(&[piston.clone(), stone.clone()], &[], &zero, 32)?;
        assert_eq!(result.status, 0, "{engine}: {result:?}");
        assert_eq!(
            result.minimal_push_limit, 1,
            "{engine}: the extension must execute, rather than be cancelled"
        );
    }
    Ok(())
}

#[test]
fn all_engines_wait_for_delayed_actions_and_release_power() -> Result<()> {
    let fixture = blocks(include_bytes!("../../../schemas/test_engine_2.schematic"))?;
    let observer = fixture
        .iter()
        .find(|b| b.name.ends_with("observer"))
        .unwrap();
    let delayed = [StartingStep::Update {
        tick: 50,
        pos: observer.pos.components(),
    }];
    let lamp = vec![schematic::normalize(Block {
        pos: Pos::default(),
        name: "minecraft:redstone_lamp".into(),
        properties: Default::default(),
    })?];
    // The overlap must keep the lamp powered until tick 30. Its turn-off delay is another 4 ticks.
    let power = [
        StartingStep::Power {
            tick: 0,
            pos: [0, 0, 0],
            duration: 20,
        },
        StartingStep::Power {
            tick: 10,
            pos: [0, 0, 0],
            duration: 20,
        },
    ];
    for engine in Engine::ALL {
        // The fixture uses slime and observers, which Beta 1.7.3 and 1.5 do not simulate.
        if !matches!(
            engine,
            Engine::Mcb173CoreRails | Engine::Mc15CoreTnt | Engine::Mc18CoreTnt
        ) {
            let result = engine.trial_starting_sequence(&fixture, &[], &delayed, 150)?;
            assert_eq!(result.status, 1, "{engine}: {result:?}");
            assert_eq!(result.period, 10, "{engine}");
            assert!(
                result.start >= 50,
                "{engine}: accepted before the startup finished: {result:?}"
            );
        }
        // Beta 1.7.3 has no redstone lamp.
        if engine == Engine::Mcb173CoreRails {
            continue;
        }
        let result = engine.trial_starting_sequence(&lamp, &[], &power, 80)?;
        assert_eq!(result.status, 0, "{engine}: {result:?}");
        assert!(
            result.start >= 34,
            "{engine}: lamp did not remain powered for both pulses: {result:?}"
        );
        assert!(result.start < 40, "{engine}: power did not end: {result:?}");
        let many_pulses = vec![
            StartingStep::Power {
                tick: 0,
                pos: [0, 0, 0],
                duration: 1
            };
            256
        ];
        let result = engine.trial_starting_sequence(&lamp, &[], &many_pulses, 16)?;
        assert_eq!(result.status, 0, "{engine}");
        assert!(result.start >= 5, "{engine}: {result:?}");
    }
    Ok(())
}

#[test]
fn sequence_transforms_match_between_serial_and_parallel_preparation() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.litematic");
    std::fs::write(&path, dual_observer())?;
    std::fs::write(
        path.with_extension("json"),
        serde_json::to_vec(&serde_json::json!({"starting_sequence": simultaneous()}))?,
    )?;
    let prepare = |jobs| -> Result<_> {
        rayon::ThreadPoolBuilder::new()
            .num_threads(jobs)
            .build()?
            .install(|| import::prepare(&path, temp.path(), 600))
    };
    let serial = prepare(1)?;
    let parallel = prepare(4)?;
    assert_eq!(serial.modes, parallel.modes);
    assert_eq!(serial.engine_results, parallel.engine_results);
    let serial_optimization = serial.optimization.unwrap();
    let parallel_optimization = parallel.optimization.unwrap();
    assert_eq!(serial_optimization.report, parallel_optimization.report);
    assert_eq!(serial_optimization.ir, parallel_optimization.ir);
    assert_eq!(serial.modes[0].transformation_mask, 584400799761);
    assert_eq!(serial.modes[0].pinhole_size, Some(56));
    Ok(())
}

#[test]
fn transformed_timeout_leaves_the_saved_orientation_verified() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.litematic");
    std::fs::write(
        &path,
        include_bytes!("../../../catalog/1.11/bidirectional/Bidirectional Horizontal 2 blocks per s by Dryhb [FM-49].litematic"),
    )?;
    let sequence = [StartingStep::Power {
        tick: 0,
        pos: [2, 1, 1],
        duration: 0,
    }];
    std::fs::write(
        path.with_extension("json"),
        serde_json::to_vec(&serde_json::json!({"starting_sequence": sequence}))?,
    )?;

    // The saved orientation finds its cycle at tick 15. Transformation 1 has yet to repeat.
    let prepared = import::prepare(&path, temp.path(), 15)?;
    assert_eq!(prepared.modes.len(), 1);
    let mode = &prepared.modes[0];
    assert_eq!((mode.x, mode.y, mode.z), (1, 0, 0));
    assert_eq!(mode.cycle_gt, CycleTicks::Simulated(10));
    assert_eq!(mode.transformation_mask & 0b11, 0b01);
    assert!(mode.transformation_mask.count_ones() > 1);

    let error = import::prepare(&path, temp.path(), 14).err().unwrap();
    let message = format!("{error:#}");
    assert!(
        message.contains("transformation 0: starting_sequence"),
        "{message}"
    );
    assert!(
        message.contains("tick budget exhausted after 14 ticks without a repeated state"),
        "{message}"
    );
    Ok(())
}

#[test]
fn independent_sequences_find_both_directions() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.schematic");
    std::fs::write(
        &path,
        include_bytes!("../../../schemas/test_engine_2.schematic"),
    )?;
    let pulses = [
        [StartingStep::Power {
            tick: 0,
            pos: [0, 0, 0],
            duration: 0,
        }],
        [StartingStep::Power {
            tick: 0,
            pos: [2, 0, 1],
            duration: 0,
        }],
    ];
    let sidecar = path.with_extension("json");
    std::fs::write(
        &sidecar,
        serde_json::to_vec(&serde_json::json!({"starting_sequence": pulses[0]}))?,
    )?;
    let single = import::prepare(&path, temp.path(), 600)?;
    assert_eq!(single.modes.len(), 1);
    assert_eq!(single.modes[0].x, -1);

    std::fs::write(
        &sidecar,
        serde_json::to_vec(&serde_json::json!({"starting_sequence": pulses}))?,
    )?;
    let both = import::prepare(&path, temp.path(), 600)?;
    assert_eq!(both.modes.len(), 2);
    assert_eq!(both.modes[0], single.modes[0]);
    assert_eq!(both.modes[1].x, 1);
    assert_eq!(
        both.engine_results[Engine::Mc263CoreTnt.label()]
            .modes
            .len(),
        2
    );
    Ok(())
}

#[test]
fn long_machine_prepares_with_only_rotations_that_fit() -> Result<()> {
    use fmdb_core::transform::transformations;

    let mut blocks = blocks(include_bytes!("../../../schemas/test_engine_2.schematic"))?;
    let observer = blocks
        .iter()
        .find(|block| block.name == "minecraft:observer")
        .unwrap()
        .pos;
    let offset = 260;
    blocks.extend(blocks.clone().into_iter().map(|mut block| {
        block.pos.z += offset;
        block
    }));
    let sequence = [observer.z, observer.z + offset].map(|z| StartingStep::Update {
        tick: 0,
        pos: [observer.x, observer.y, z],
    });
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("long.litematic");
    let source = schematic::to_schematic(&blocks, "long machine");
    std::fs::write(
        &path,
        nucleation::formats::litematic::to_litematic(&source)?,
    )?;
    std::fs::write(
        path.with_extension("json"),
        serde_json::to_vec(&serde_json::json!({"starting_sequence": sequence}))?,
    )?;

    let prepared = import::prepare(&path, temp.path(), 600)?;
    assert!(prepared.dimensions[2] > 256);
    assert_eq!(prepared.modes.len(), 1);
    let mask = prepared.modes[0].transformation_mask;
    assert_eq!(mask & 1, 1);
    assert!(mask.count_ones() > 1);
    for (index, transform) in transformations().into_iter().enumerate() {
        if transform.0[1][2] != 0 {
            assert_eq!(mask & (1 << index), 0, "transformation {index}");
        }
    }
    for engine in Engine::ALL
        .into_iter()
        .filter(|&engine| engine != Engine::Upstream)
    {
        let result = &prepared.engine_results[engine.label()];
        assert!(result.modes.is_empty());
        assert!(result.errors[0].starts_with("Skipped:"));
    }
    Ok(())
}

fn image() -> Result<Vec<u8>> {
    let mut bytes = Vec::new();
    let image = image::RgbImage::from_fn(640, 480, |x, y| {
        image::Rgb([(x % 256) as u8, (y % 256) as u8, 64])
    });
    image::codecs::webp::WebPEncoder::new_lossless(&mut bytes).encode(
        image.as_raw(),
        640,
        480,
        image::ExtendedColorType::Rgb8,
    )?;
    Ok(bytes)
}

#[test]
fn optimization_flag_removes_and_regenerates_the_variant_without_losing_startup() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.schematic");
    let original = include_bytes!("../../../catalog/1.8/unidirectional/Unidirectional Horizontal 4.444 blocks per s by ilmango, MythicalPingu [FM-1509].schematic");
    std::fs::write(&path, original)?;
    let mut archive = Archive::memory()?;
    let prepared = import::prepare(&path, temp.path(), 600)?;
    let id = archive.put(&prepared, &image()?, 600)?;
    let initial = archive.blobs(id)?;
    assert!(initial.optimized_ir.is_some());
    let has_publication = |archive: &Archive| -> Result<bool> {
        Ok(archive.connection.query_row(
            "SELECT EXISTS(SELECT 1 FROM optimized_publication WHERE machine_id=?1)",
            [id],
            |row| row.get(0),
        )?)
    };
    assert!(has_publication(&archive)?);

    std::fs::write(path.with_extension("json"), br#"{"optimize":false}"#)?;
    let report = import::import_directory(&mut archive, temp.path(), 600)?;
    assert!(report.failed.is_empty(), "{:?}", report.failed);
    let disabled = archive.blobs(id)?;
    assert!(disabled.optimized_ir.is_none());
    assert!(!has_publication(&archive)?);
    assert_eq!(disabled.original, original);
    assert_eq!(
        disabled.optimization.unwrap().starting_sequence,
        initial.optimization.unwrap().starting_sequence
    );

    let sidecar = temp
        .path()
        .join(disabled.source_path)
        .with_extension("json");
    std::fs::write(sidecar, br#"{"optimize":true}"#)?;
    let report = import::import_directory(&mut archive, temp.path(), 600)?;
    assert!(report.failed.is_empty(), "{:?}", report.failed);
    assert_eq!(archive.blobs(id)?.optimized_ir, initial.optimized_ir);
    assert!(has_publication(&archive)?);
    assert_eq!(
        import::import_directory(&mut archive, temp.path(), 600)?.unchanged,
        1
    );
    import::verify(&archive, temp.path(), false)?;
    Ok(())
}

#[test]
fn recipe_edits_recompute_modes_preserve_ids_and_roll_back_failed_changes() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.schematic");
    std::fs::write(
        &path,
        include_bytes!("../../../schemas/test_engine_2.schematic"),
    )?;
    let mut archive = Archive::memory()?;
    let prepared = import::prepare(&path, temp.path(), 600)?;
    let id = archive.put(&prepared, &image()?, 600)?;
    assert_eq!(prepared.modes.len(), 2);
    let stored = archive.blobs(id)?.optimization.unwrap();
    let engine: Engine = stored.simulation_engine.parse()?;
    assert_eq!(stored.starting_sequence.len(), prepared.modes.len());
    for (steps, mode) in stored.starting_sequence.iter().zip(&prepared.modes) {
        assert!(matches!(
            steps.as_slice(),
            [StartingStep::Activate { tick: 0, .. }]
        ));
        let trial = engine.trial_starting_sequence(&prepared.blocks, &[], steps, 600)?;
        assert_eq!(trial.status, 1);
        assert_eq!(trial.shift.components(), [mode.x, mode.y, mode.z]);
        assert_eq!(Some(trial.period), mode.cycle_gt.as_u32());
    }
    let observer = prepared
        .blocks
        .iter()
        .find(|b| b.name.ends_with("observer"))
        .unwrap();
    let sequence = [StartingStep::Update {
        tick: 10,
        pos: observer.pos.components(),
    }];
    std::fs::write(
        path.with_extension("json"),
        serde_json::to_vec(&serde_json::json!({"starting_sequence":sequence}))?,
    )?;
    let report = import::import_directory(&mut archive, temp.path(), 600)?;
    assert!(report.failed.is_empty(), "{:?}", report.failed);
    assert_eq!((report.imported, report.metadata_updated), (1, 0));
    let machine = &archive.catalog()?.machines[0];
    assert_eq!(machine.id, id);
    assert_eq!(machine.movement_modes.len(), 1);
    assert_eq!(
        archive.blobs(id)?.optimization.unwrap().starting_sequence,
        [sequence.to_vec()]
    );
    let sidecar = temp
        .path()
        .join(archive.blobs(id)?.source_path)
        .with_extension("json");
    let before = archive.blobs(id)?.metadata;
    std::fs::write(
        &sidecar,
        r#"{"starting_sequence":[{"tick":0,"action":"update","pos":[100,0,0]}]}"#,
    )?;
    let rejected = import::import_directory(&mut archive, temp.path(), 600)?;
    assert_eq!(rejected.failed.len(), 1);
    assert_eq!(archive.blobs(id)?.metadata, before);
    assert_eq!(archive.catalog()?.machines[0].movement_modes.len(), 1);
    std::fs::remove_file(&sidecar)?;
    let restored = import::import_directory(&mut archive, temp.path(), 600)?;
    assert!(restored.failed.is_empty(), "{:?}", restored.failed);
    assert_eq!(restored.imported, 1);
    assert_eq!(archive.catalog()?.machines[0].id, id);
    assert_eq!(archive.catalog()?.machines[0].movement_modes.len(), 2);
    Ok(())
}

#[test]
fn invalid_sequences_are_rejected_before_simulation() -> Result<()> {
    for json in [
        r#"{"starting_sequence":[[]]}"#,
        r#"{"starting_sequence":[{"tick":-1,"action":"update","pos":[0,0,0]}]}"#,
        r#"{"starting_sequence":[{"tick":0,"action":"update","pos":[0,0]}]}"#,
        r#"{"starting_sequence":[{"tick":0,"action":"power","pos":[0,0,0]}]}"#,
        r#"{"starting_sequence":[{"tick":0,"action":"update","pos":[0,0,0],"duration":2}]}"#,
        r#"{"starting_sequence":[{"tick":0,"action":"poke","pos":[0,0,0]}]}"#,
        r#"{"starting_sequence":[{"tick":0,"action":"update","pos":[2147483647,0,0]}]}"#,
        r#"{"starting_sequence":[{"tick":4294967295,"action":"power","pos":[0,0,0],"duration":2}]}"#,
    ] {
        assert!(
            serde_json::from_str::<import::Metadata>(json)
                .and_then(|m| m.validate().map_err(serde::de::Error::custom))
                .is_err(),
            "{json}"
        );
    }
    let blocks = blocks(dual_observer())?;
    let sequence = [StartingStep::Power {
        tick: 9,
        pos: [3, 1, 1],
        duration: 2,
    }];
    assert!(Engine::Mc263CoreTnt
        .trial_starting_sequence(&blocks, &[], &sequence, 10)
        .unwrap_err()
        .to_string()
        .contains("finish before"));
    Ok(())
}
