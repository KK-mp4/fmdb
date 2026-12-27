use anyhow::{Context, Result};
use fmdb_core::{AssumedMcjeVersionSupport, Block, Pos, TRANSFORMATION_BITS};
use fmdb_native::{
    archive::Archive,
    export::{verified_export, TARGETS},
    import, schematic,
};
use std::path::PathBuf;

fn sample(name: &str) -> PathBuf {
    fmdb_native::project_root().join("schemas").join(name)
}
fn catalog_source(id: i64) -> PathBuf {
    let root = fmdb_native::project_root();
    let archive = Archive::read_only(&root.join("data/fmdb.sqlite3")).unwrap();
    root.join("catalog")
        .join(archive.blobs(id).unwrap().source_path)
}
fn prepared(name: &str) -> import::Prepared {
    import::prepare(
        &sample(name),
        &fmdb_native::project_root().join("schemas"),
        6000,
    )
    .unwrap()
}

#[test]
fn supplied_engines_move_and_unknown_metadata_is_valid() {
    let one = prepared("test_engine_1.schematic");
    assert_eq!(one.modes.len(), 1);
    assert!(one.modes[0].x < 0);
    assert_eq!((one.modes[0].y, one.modes[0].z), (0, 0));
    let two = prepared("test_engine_2.schematic");
    assert_eq!(two.modes.len(), 2);
    assert!(two.modes.iter().any(|m| m.x > 0));
    assert!(two.modes.iter().any(|m| m.x < 0));
    for p in [&one, &two] {
        assert!(p.metadata.designers.is_empty());
        assert!(p.metadata.timestamp().unwrap().is_none());
        assert!(p.metadata.source_url.is_none());
        assert_eq!(p.source_data_version, None); // MCEdit containers do not identify a game version.
        for m in &p.modes {
            assert!(m.cycle_gt.as_u32().is_some_and(|ticks| ticks > 0));
            assert_eq!(m.transformation_mask & 1, 1);
            assert_eq!(m.transformation_mask & !TRANSFORMATION_BITS, 0);
        }
    }
}

#[test]
fn supplied_corpus_has_explicit_acceptance_and_rejection_expectations() -> Result<()> {
    let expectations: serde_json::Value = serde_json::from_str(include_str!(
        "../../../tests/fixtures/sample_expectations.json"
    ))?;
    for (name, expected) in expectations.as_object().unwrap() {
        let result = import::prepare(
            &sample(name),
            &fmdb_native::project_root().join("schemas"),
            6000,
        );
        if expected["accepted"] == true {
            let p = result.unwrap_or_else(|e| panic!("{name}: {e:#}"));
            assert_eq!(
                serde_json::json!(p.blocks.len()),
                expected["block_count"],
                "{name}"
            );
            assert_eq!(
                serde_json::json!(p.dimensions),
                expected["dimensions"],
                "{name}"
            );
            assert_eq!(
                serde_json::to_value(p.modes)?,
                expected["movement_modes"],
                "{name}"
            );
        } else {
            let error = match result {
                Ok(_) => panic!("unexpected acceptance: {name}"),
                Err(error) => format!("{error:#}"),
            };
            assert!(
                error.contains(expected["error"].as_str().unwrap()),
                "{name}: {error}"
            );
        }
    }
    Ok(())
}

#[test]
fn self_returning_engine_has_a_nineteen_cell_opening_in_both_directions() -> Result<()> {
    let root = fmdb_native::project_root().join("catalog");
    let p = import::prepare(&catalog_source(45), &root, 6000)?;
    assert_eq!(p.modes.len(), 2);
    for mode in &p.modes {
        assert_eq!(mode.pinhole_size, Some(19));
    }
    Ok(())
}

#[test]
fn optimized_catalog_variant_replays_with_a_smaller_pinhole() -> Result<()> {
    let root = fmdb_native::project_root().join("catalog");
    let prepared = import::prepare(&catalog_source(1509), &root, 6000)?;
    let optimization = prepared
        .optimization
        .context("missing optimization report")?;
    let variant = optimization
        .report
        .variant
        .context("missing optimized variant")?;
    let snapshot = optimization.ir.context("missing optimized snapshot")?;
    let schematic = nucleation::formats::snapshot::from_snapshot(&snapshot)?;
    let blocks = schematic::extract(&schematic)?;
    let engine: fmdb_native::engine::Engine = optimization.report.simulation_engine.parse()?;
    let mode = &prepared.modes[0];
    let trial =
        engine.trial_starting_sequence(&blocks, &[], &variant.starting_sequence[0], 6000)?;
    assert_eq!(trial.status, 1);
    assert_eq!(trial.shift.components(), [mode.x, mode.y, mode.z]);
    assert_eq!(Some(trial.period), mode.cycle_gt.as_u32());
    assert_eq!(variant.pinhole_sizes, [trial.pinhole_size]);
    assert!(Some(trial.pinhole_size) < mode.pinhole_size);
    Ok(())
}

#[test]
fn sticky_piston_swaps_keep_both_catalog_flight_directions() -> Result<()> {
    let root = fmdb_native::project_root().join("catalog");
    let prepared = import::prepare(&catalog_source(1355), &root, 6000)?;
    let optimization = prepared
        .optimization
        .context("missing optimization report")?;
    let variant = optimization
        .report
        .variant
        .context("missing optimized variant")?;
    assert!(variant.sticky_piston_swaps >= 2);
    let snapshot = optimization.ir.context("missing optimized snapshot")?;
    let schematic = nucleation::formats::snapshot::from_snapshot(&snapshot)?;
    let blocks = schematic::extract(&schematic)?;
    let engine: fmdb_native::engine::Engine = optimization.report.simulation_engine.parse()?;

    assert_eq!(prepared.modes.len(), 2);
    assert_eq!(variant.starting_sequence.len(), prepared.modes.len());
    for (mode, start) in prepared.modes.iter().zip(&variant.starting_sequence) {
        let trial = engine.trial_starting_sequence(&blocks, &[], start, 6000)?;
        assert_eq!(trial.status, 1);
        assert_eq!(trial.shift.components(), [mode.x, mode.y, mode.z]);
        assert_eq!(Some(trial.period), mode.cycle_gt.as_u32());
    }
    Ok(())
}

#[test]
fn vertical_catalog_engines_start_from_independent_piston_pulses() -> Result<()> {
    for (id, name, period, count) in [
        (20, "cool_mann_vertical", 11, 5),
        (21, "dryhb_vertical", 25, 13),
    ] {
        let root = fmdb_native::project_root().join("catalog");
        let p = import::prepare(&catalog_source(id), &root, 6000)?;
        assert_eq!(p.blocks.len(), count);
        assert!(
            p.modes
                .iter()
                .any(|m| (m.x, m.y, m.z, m.cycle_gt.as_u32()) == (0, 1, 0, Some(period))),
            "{name}"
        );
        if id == 20 {
            assert_eq!(p.modes[0].pinhole_size, Some(2));
            assert_eq!(fmdb_core::minimal_push_limit(&p.modes), Some(4));
        }
        let mut pulsed = false;
        for b in &p.blocks {
            if ["minecraft:piston", "minecraft:sticky_piston"].contains(&b.name.as_str()) {
                let natural = fmdb_native::simulation::trial(&p.blocks, b.pos, 6000)?;
                assert_ne!(
                    natural.status, 1,
                    "{name}: should need a starting power pulse"
                );
                let pulse =
                    fmdb_native::simulation::trial_activation(&p.blocks, b.pos, 6000, true)?;
                pulsed |= pulse.status == 1 && pulse.shift.y == 1 && pulse.period == period;
            }
        }
        assert!(
            pulsed,
            "{name}: at least one piston pulse must start the complete engine"
        );
    }
    Ok(())
}

#[test]
fn classic_reader_preserves_observers_slime_and_legacy_states() {
    let (_, mut s) =
        schematic::decode(&std::fs::read(sample("test_engine_2.schematic")).unwrap()).unwrap();
    s.convert_to_canonical();
    let blocks = schematic::normalized_blocks(&s).unwrap();
    assert_eq!(
        blocks
            .iter()
            .filter(|b| b.name == "minecraft:observer")
            .count(),
        2
    );
    assert_eq!(
        blocks
            .iter()
            .filter(|b| b.name == "minecraft:slime_block")
            .count(),
        2
    );
    let observer = blocks
        .iter()
        .find(|b| b.name == "minecraft:observer")
        .unwrap();
    assert_ne!(observer.properties.get("facing").unwrap(), "up");
}

#[test]
fn normalization_keeps_functional_blocks_and_rejects_unsupported_content() {
    let block = |name: &str| Block {
        pos: Pos::default(),
        name: format!("minecraft:{name}"),
        properties: Default::default(),
    };
    assert_eq!(
        schematic::normalize(block("iron_block")).unwrap().name,
        "minecraft:cobblestone"
    );
    assert_eq!(
        schematic::normalize(block("white_stained_glass"))
            .unwrap()
            .name,
        "minecraft:glass"
    );
    for name in [
        "terracotta",
        "hardened_clay",
        "stained_hardened_clay",
        "stained_harden_clay",
    ] {
        assert_eq!(
            schematic::normalize(block(name)).unwrap().name,
            "minecraft:cobblestone"
        );
    }
    for color in [
        "white",
        "orange",
        "magenta",
        "light_blue",
        "yellow",
        "lime",
        "pink",
        "gray",
        "light_gray",
        "cyan",
        "purple",
        "blue",
        "brown",
        "green",
        "red",
        "black",
    ] {
        let pane = schematic::normalize(block(&format!("{color}_stained_glass_pane"))).unwrap();
        assert_eq!(pane.name, "minecraft:cobblestone_wall");
        let plain = schematic::normalize(block(&format!("{color}_terracotta"))).unwrap();
        assert_eq!(plain.name, "minecraft:cobblestone");
        assert!(plain.properties.is_empty());
        for facing in ["north", "east", "south", "west"] {
            let mut glazed = block(&format!("{color}_glazed_terracotta"));
            glazed.properties.insert("facing".into(), facing.into());
            let normalized = schematic::normalize(glazed).unwrap();
            assert_eq!(normalized.name, "minecraft:orange_glazed_terracotta");
            assert_eq!(normalized.properties["facing"], facing);
            fmdb_native::simulation::legacy_state(&normalized).unwrap();
        }
    }
    for name in [
        "piston",
        "observer",
        "redstone_block",
        "slime_block",
        "honey_block",
        "tnt",
        "sand",
        "anvil",
        "chipped_anvil",
        "damaged_anvil",
        "powered_rail",
        "redstone_lamp",
        "note_block",
    ] {
        assert_eq!(
            schematic::normalize(block(name)).unwrap().name,
            format!("minecraft:{name}")
        );
    }
    for name in [
        "water",
        "lava",
        "red_sand",
        "gravel",
        "redstone_wire",
        "iron_bars",
    ] {
        assert!(schematic::normalize(block(name)).is_err(), "{name}");
    }
    for name in ["oak_slab", "glass_pane", "blue_stained_glass_pane"] {
        let mut wet = block(name);
        wet.properties.insert("waterlogged".into(), "true".into());
        assert!(schematic::normalize(wet).is_err());
    }
    assert_eq!(
        schematic::normalize(block("oak_trapdoor")).unwrap().name,
        "minecraft:iron_trapdoor"
    );
}

#[test]
fn import_normalizes_glass_panes_as_connected_walls() -> Result<()> {
    let mut source = prepared("test_engine_1.schematic").schematic;
    for (x, name) in [
        (0, "minecraft:glass_pane"),
        (4, "minecraft:blue_stained_glass_pane"),
    ] {
        source.set_block(
            x,
            0,
            1,
            &nucleation::BlockState::new(name)
                .with_property("north", "true")
                .with_property("east", "false")
                .with_property("waterlogged", "false"),
        );
    }
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.litematic");
    std::fs::write(
        &path,
        nucleation::formats::litematic::to_litematic(&source)?,
    )?;
    let imported = import::prepare(&path, temp.path(), 6000)?;
    for x in [0, 4] {
        let wall = imported
            .blocks
            .iter()
            .find(|b| b.pos == Pos::new(x, 0, 1))
            .context("missing normalized pane")?;
        assert_eq!(wall.name, "minecraft:cobblestone_wall");
        assert_eq!(wall.properties["north"], "low");
        assert_eq!(wall.properties["east"], "none");
        assert_eq!(wall.properties["up"], "true");
        assert!(!wall.properties.contains_key("waterlogged"));
    }
    verified_export(&imported.schematic, "1.15.2", "litematic")?;
    Ok(())
}

#[test]
fn import_checks_version_before_replacing_wall_and_terracotta_materials() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.litematic");
    let prepare = |source: &nucleation::UniversalSchematic| {
        std::fs::write(&path, nucleation::formats::litematic::to_litematic(source)?)?;
        import::prepare(&path, temp.path(), 6000)
    };
    let mut source = prepared("test_engine_1.schematic").schematic;
    source.set_block(
        0,
        0,
        1,
        &nucleation::BlockState::new("minecraft:red_terracotta"),
    );
    let terracotta = prepare(&source)?;
    assert_eq!(
        terracotta.assumed_mcje_version_support,
        AssumedMcjeVersionSupport::V1_8
    );
    assert!(terracotta
        .blocks
        .iter()
        .any(|b| b.pos == Pos::new(0, 0, 1) && b.name == "minecraft:cobblestone"));
    verified_export(&terracotta.schematic, "1.12.2", "litematic")?;

    // The slime block immediately north of the wall connects to it.
    source.set_block(
        4,
        0,
        1,
        &nucleation::BlockState::new("minecraft:mossy_cobblestone_wall")
            .with_property("north", "low"),
    );
    let imported = prepare(&source).context("wall version routing")?;
    assert_eq!(
        imported.assumed_mcje_version_support,
        AssumedMcjeVersionSupport::V1_8
    );
    assert!(imported
        .blocks
        .iter()
        .any(|b| b.name == "minecraft:cobblestone_wall" && b.properties["north"] == "low"));
    use fmdb_native::engine::Engine;
    let mc115 = Engine::Mc115CoreTnt.label();
    let modern = Engine::Mc263CoreTnt.label();
    assert_eq!(
        imported.verified["movement_modes"],
        [
            Engine::Mc18CoreTnt.label(),
            Engine::Mc112CoreTnt.label(),
            mc115,
            modern
        ]
    );

    // Replace all slime with honey in a working machine: mixed slime/honey do not adhere.
    let fixture = prepared("test_engine_2.schematic");
    source = fixture.schematic;
    for block in fixture
        .blocks
        .iter()
        .filter(|b| b.name == "minecraft:slime_block")
    {
        source.set_block(
            block.pos.x,
            block.pos.y,
            block.pos.z,
            &nucleation::BlockState::new("minecraft:honey_block"),
        );
    }
    let imported = prepare(&source).context("honey version routing")?;
    assert_eq!(
        imported.assumed_mcje_version_support,
        AssumedMcjeVersionSupport::V1_15
    );
    assert_eq!(imported.verified["movement_modes"], [mc115, modern]);
    assert!(verified_export(&imported.schematic, "1.12.2", "litematic").is_err());
    Ok(())
}

#[test]
fn tnt_payload_imports_with_dryhb_statistics_and_a_real_transformation_mask() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("tnt-engine.litematic");
    let mut source = prepared("test_engine_2.schematic").schematic;
    source.set_block(2, 0, -1, &nucleation::BlockState::new("minecraft:tnt"));
    std::fs::write(
        &path,
        nucleation::formats::litematic::to_litematic(&source)?,
    )?;
    let machine = import::prepare(&path, temp.path(), 600)?;
    let dryhb = fmdb_native::engine::Engine::Mc112CoreTnt.label();
    let xcom = fmdb_native::engine::Engine::Upstream.label();
    assert!(!machine.modes.is_empty());
    assert!(machine
        .modes
        .iter()
        .all(|mode| mode.transformation_mask & 1 == 1));
    assert!(machine
        .modes
        .iter()
        .any(|mode| mode.transformation_mask != 1));
    for id in ["movement_modes", "minimal_push_limit", "pinhole_size"] {
        assert!(machine.verified[id].iter().any(|engine| engine == dryhb));
        assert!(!machine.verified[id].iter().any(|engine| engine == xcom));
    }
    assert!(machine.engine_results[xcom].errors[0].starts_with("Skipped:"));
    assert!(!fmdb_native::stats::stale(&machine.engine_results));
    verified_export(&machine.schematic, "1.12.2", "litematic")?;
    Ok(())
}

#[test]
fn supported_entities_survive_schematic_export() -> Result<()> {
    let mut source = schematic::to_schematic(
        &[Block {
            pos: Pos::default(),
            name: "minecraft:stone".into(),
            properties: Default::default(),
        }],
        "minecart",
    );
    for (i, kind) in [
        "minecart",
        "chest_minecart",
        "hopper_minecart",
        "furnace_minecart",
        "tnt",
        "falling_block",
    ]
    .into_iter()
    .enumerate()
    {
        let mut entity =
            nucleation::Entity::new(format!("minecraft:{kind}"), (i as f64 + 0.5, 1., 0.5));
        entity.nbt.insert(
            "Motion".into(),
            nucleation::NbtValue::List(vec![
                nucleation::NbtValue::Double(0.125),
                nucleation::NbtValue::Double(0.),
                nucleation::NbtValue::Double(-0.25),
            ]),
        );
        if kind == "falling_block" {
            entity.nbt.insert(
                "BlockState".into(),
                nucleation::NbtValue::Compound(
                    [(
                        "Name".into(),
                        nucleation::NbtValue::String("minecraft:sand".into()),
                    )]
                    .into(),
                ),
            );
        }
        if kind == "tnt" {
            entity
                .nbt
                .insert("fuse".into(), nucleation::NbtValue::Int(17));
        }
        let fall_distance = if kind == "minecart" { 0. } else { 4. };
        entity.nbt.insert(
            "fall_distance".into(),
            nucleation::NbtValue::Double(fall_distance),
        );
        if kind == "chest_minecart" || kind == "hopper_minecart" {
            entity.nbt.insert(
                "Items".into(),
                nucleation::NbtValue::List(vec![nucleation::NbtValue::Compound(
                    [
                        ("Slot".into(), nucleation::NbtValue::Byte(0)),
                        (
                            "id".into(),
                            nucleation::NbtValue::String("minecraft:stone".into()),
                        ),
                        ("count".into(), nucleation::NbtValue::Int(7)),
                        (
                            "components".into(),
                            nucleation::NbtValue::Compound(Default::default()),
                        ),
                    ]
                    .into(),
                )]),
            );
        }
        source.add_entity(entity);
    }
    for (version, _) in TARGETS {
        verified_export(&source, version, "litematic")?;
    }
    Ok(())
}

#[test]
fn parallel_import_keeps_ids_duplicate_handling_and_file_moves_deterministic() -> Result<()> {
    let image = test_image();
    let first = prepared("test_engine_1.schematic");
    let second = prepared("test_engine_2.schematic");
    let run = |jobs| -> Result<_> {
        let temp = tempfile::tempdir()?;
        let mut archive = Archive::memory()?;
        for (name, seed) in [("01.schematic", &first), ("02.schematic", &second)] {
            let path = temp.path().join(name);
            std::fs::write(&path, &seed.original)?;
            let mut machine = import::prepare(&path, temp.path(), 6000)?;
            // Force preparation while preserving cached thumbnails, so this test
            // exercises CPU work and ordered writes without launching a renderer.
            machine.engine_results.clear();
            archive.put(&machine, &image, 6000)?;
        }
        std::fs::write(temp.path().join("03-duplicate.schematic"), &first.original)?;
        std::fs::write(temp.path().join("04-invalid.schematic"), b"invalid NBT")?;
        let pool = rayon::ThreadPoolBuilder::new().num_threads(jobs).build()?;
        let report = pool.install(|| import::import_directory(&mut archive, temp.path(), 6000))?;
        assert_eq!(
            (report.imported, report.relocated, report.failed.len()),
            (2, 2, 2)
        );
        assert!(report.failed[0].error.contains("duplicate source bytes"));
        assert!(temp.path().join("03-duplicate.schematic").exists());
        assert!(temp.path().join("04-invalid.schematic").exists());
        let catalog = archive.catalog()?;
        for machine in &catalog.machines {
            assert!(temp
                .path()
                .join(archive.blobs(machine.id)?.source_path)
                .exists());
        }
        Ok(catalog)
    };
    assert_eq!(run(1)?, run(4)?);
    Ok(())
}

fn test_image() -> Vec<u8> {
    let mut bytes = Vec::new();
    let image = image::RgbImage::from_fn(640, 480, |x, y| {
        image::Rgb([(x % 256) as u8, (y % 256) as u8, 64])
    });
    image::codecs::webp::WebPEncoder::new_lossless(&mut bytes)
        .encode(image.as_raw(), 640, 480, image::ExtendedColorType::Rgb8)
        .unwrap();
    bytes
}

#[test]
fn transactions_deduplicate_and_roll_back_designers_and_updates() -> Result<()> {
    let mut archive = Archive::memory()?;
    let mut p = prepared("test_engine_1.schematic");
    p.metadata.designers = vec![import::DesignerInput::Username("unknown.engine".into())];
    let webp = test_image();
    let first = archive.put(&p, &webp, 6000)?;
    p.metadata.source_url = Some("https://example.com/engine".into());
    assert_eq!(archive.put(&p, &webp, 6000)?, first);
    assert_eq!(archive.catalog()?.machines.len(), 1);
    let stored = &archive.catalog()?.machines[0];
    assert_eq!(stored.movement_modes, p.modes);
    assert_eq!(stored.minimal_push_limit, Some(4));
    assert_eq!(
        stored.assumed_mcje_version_support,
        Some(AssumedMcjeVersionSupport::V1_8)
    );
    let before = archive.blobs(first)?.original;
    p.metadata.designers = vec![import::DesignerInput::Username("rolled.back".into())];
    p.original_format = "nbt".into();
    assert!(archive.put(&p, &webp, 6000).is_err());
    assert_eq!(
        archive
            .connection
            .query_row("SELECT count(*) FROM designers", [], |r| r.get::<_, i64>(0))?,
        1
    );
    assert_eq!(archive.blobs(first)?.original, before);
    assert_eq!(
        archive.catalog()?.machines[0].designers[0]
            .dc_username
            .as_deref(),
        Some("unknown.engine")
    );
    assert!(archive.put(&p, b"not webp", 6000).is_err());
    Ok(())
}

#[test]
fn incremental_import_preserves_machine_data_and_tracks_sidecar_changes() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.schematic");
    std::fs::copy(sample("test_engine_1.schematic"), &path)?;
    let mut archive = Archive::memory()?;
    let machine = import::prepare(&path, temp.path(), 6000)?;
    let id = archive.put(&machine, &test_image(), 6000)?;
    archive.connection.execute_batch(
        "CREATE TRIGGER preserve_machine BEFORE UPDATE OF original_file, ir, isometric, viewer,
             block_palette, movement_modes, max_ticks ON flying_machines
         BEGIN SELECT RAISE(ABORT, 'generated machine data updated'); END;",
    )?;

    let seeded = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert!(seeded.failed.is_empty());
    assert_eq!(seeded.unchanged, 1);
    assert_eq!(seeded.relocated, 1);
    assert!(!path.exists());
    let mut sidecar = temp
        .path()
        .join(archive.blobs(id)?.source_path)
        .with_extension("json");
    let before = archive.connection.total_changes();
    let unchanged = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!(unchanged.unchanged, 1);
    assert_eq!(archive.connection.total_changes(), before);
    assert_eq!(unchanged.hashes, vec![machine.original_sha256]);
    archive.prune_to(&unchanged.hashes)?;

    let description = "\u{1f680}".repeat(140);
    let mut metadata = serde_json::json!({
        "designers": ["updated.designer"],
        "creation_date": "2022-04-24T01:17:00Z",
        "source_url": "https://example.com/engine",
        "description": description,
    });
    std::fs::write(&sidecar, serde_json::to_vec(&metadata)?)?;
    let updated = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert!(updated.failed.is_empty());
    assert_eq!((updated.imported, updated.metadata_updated), (0, 1));
    assert_eq!(updated.relocated, 1);
    sidecar = temp
        .path()
        .join(archive.blobs(id)?.source_path)
        .with_extension("json");
    let catalog = archive.catalog()?;
    let stored = &catalog.machines[0];
    assert_eq!(stored.id, id);
    assert_eq!(
        stored.designers[0].dc_username.as_deref(),
        Some("updated.designer")
    );
    assert_eq!(stored.creation_date, Some(1_650_763_020));
    assert_eq!(
        stored.source_url.as_deref(),
        Some("https://example.com/engine")
    );
    assert_eq!(stored.movement_modes, machine.modes);
    let stored_metadata: import::Metadata = serde_json::from_str(&archive.blobs(id)?.metadata)?;
    assert_eq!(
        stored_metadata.description.as_deref(),
        Some(description.as_str())
    );

    let before = archive.connection.total_changes();
    metadata["description"] = serde_json::json!(format!("{description}x"));
    std::fs::write(&sidecar, serde_json::to_vec(&metadata)?)?;
    let oversized = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!(oversized.failed.len(), 1);
    assert!(oversized.failed[0]
        .error
        .contains("description must be at most 140 characters"));
    assert_eq!(archive.connection.total_changes(), before);

    std::fs::write(&sidecar, b"")?;
    let invalid = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!(invalid.failed.len(), 1);
    assert_eq!(archive.connection.total_changes(), before);

    std::fs::remove_file(&sidecar)?;
    let removed = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!((removed.imported, removed.metadata_updated), (0, 1));
    let catalog = archive.catalog()?;
    let stored = &catalog.machines[0];
    assert!(stored.designers.is_empty());
    assert_eq!(stored.creation_date, None);
    assert_eq!(stored.source_url, None);
    let stored_metadata: import::Metadata = serde_json::from_str(&archive.blobs(id)?.metadata)?;
    assert_eq!(stored_metadata.description, None);
    Ok(())
}

#[test]
fn designer_profiles_resolve_by_any_field_and_reject_ambiguous_matches() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.schematic");
    std::fs::copy(sample("test_engine_1.schematic"), &path)?;
    let mut sidecar = path.with_extension("json");
    let mut archive = Archive::memory()?;
    archive.connection.execute_batch(
        "INSERT INTO designers (id, dc_username, dc_name, mc_name, youtube_name, youtube_username)
         VALUES (7, 'engine', 'Engine on Discord', 'EngineMC', 'Engine on YouTube', '@engine');",
    )?;
    std::fs::write(&sidecar, r#"{"authors":["engine"]}"#)?;
    let machine = import::prepare(&path, temp.path(), 6000)?;
    archive.put(&machine, &test_image(), 6000)?;
    let profiles = r#"{"designers":[{"dc_username":"engine","dc_user_id":"123456789012345678","display_name":"Engine"},
            {"display_name":"Engine"},
            {"dc_name":"Engine on Discord"},{"mc_name":"EngineMC"},{"dc_user_id":"123456789012345678"},
            {"youtube_name":"Engine on YouTube"},{"youtube_username":"@engine"},
            {"display_name":"Another creator"}]}"#;
    std::fs::write(&sidecar, profiles)?;
    let report = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert!(report.failed.is_empty());
    assert_eq!(report.metadata_updated, 1);
    sidecar = temp
        .path()
        .join(
            archive
                .blobs(archive.catalog()?.machines[0].id)?
                .source_path,
        )
        .with_extension("json");
    let catalog = archive.catalog()?;
    let designers = &catalog.machines[0].designers;
    assert_eq!(designers.len(), 2);
    assert_eq!(designers[0].id, 7);
    assert_eq!(designers[0].display_name.as_deref(), Some("Engine"));
    assert_eq!(designers[0].youtube_username.as_deref(), Some("@engine"));
    assert_eq!(
        designers[0].dc_user_id.as_deref(),
        Some("123456789012345678")
    );
    assert_eq!(
        designers[1].display_name.as_deref(),
        Some("Another creator")
    );
    assert_eq!(designers[1].youtube_name, None);
    assert_eq!(designers[1].dc_username, None);
    import::verify(&archive, temp.path(), false)?;

    std::fs::write(
        &sidecar,
        r#"{"designers":[{"mc_name":"EngineMC","display_name":"Another creator"}]}"#,
    )?;
    let report = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!(report.failed.len(), 1);
    assert!(report.failed[0]
        .error
        .contains("more than one designer matches"));
    assert_eq!(archive.catalog()?, catalog);

    std::fs::write(&sidecar, profiles)?;
    archive.connection.execute(
        "INSERT INTO designers (youtube_name) VALUES ('Engine on YouTube')",
        [],
    )?;
    let catalog = archive.catalog()?;
    let before = archive.connection.total_changes();
    let report = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!(report.failed.len(), 1);
    assert!(report.failed[0]
        .error
        .contains("more than one designer matches"));
    assert_eq!(archive.connection.total_changes(), before);
    assert_eq!(archive.catalog()?, catalog);
    Ok(())
}

#[test]
fn all_advertised_export_targets_round_trip() {
    let p = prepared("test_engine_2.schematic");
    for &(version, data_version) in TARGETS {
        for format in ["litematic", "schem"] {
            if format == "schem" && data_version < 1631 {
                continue;
            }
            let bytes = verified_export(&p.schematic, version, format)
                .unwrap_or_else(|e| panic!("{version}/{format}: {e:#}"));
            let (_, decoded) = schematic::decode(&bytes).unwrap();
            assert_eq!(decoded.metadata.mc_version, Some(data_version));
        }
    }
    assert!(verified_export(&p.schematic, "1.12.2", "schem").is_err());
    assert!(verified_export(&p.schematic, "1.20.4", "schematic").is_err());
}

#[test]
fn invalid_metadata_fails_before_any_database_changes() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("engine.schematic");
    std::fs::copy(sample("test_engine_1.schematic"), &path)?;
    std::fs::write(
        path.with_extension("json"),
        r#"{"creation_date":"not-a-date"}"#,
    )?;
    assert!(import::prepare(&path, temp.path(), 6000).is_err());
    Ok(())
}

#[test]
fn stationary_and_budget_exhausted_trials_are_not_movement() {
    let mut piston = Block {
        pos: Pos::default(),
        name: "minecraft:piston".into(),
        properties: Default::default(),
    };
    piston.properties.insert("facing".into(), "east".into());
    let piston = schematic::normalize(piston).unwrap();
    assert!(fmdb_native::simulation::classify(&[piston], 6000).is_err());
    let p = prepared("test_engine_2.schematic");
    let observer = p
        .blocks
        .iter()
        .find(|b| b.name == "minecraft:observer")
        .unwrap();
    assert!(fmdb_native::simulation::trial(&p.blocks, observer.pos, 1).is_err());
    let mut launch = p.blocks.clone();
    launch.push(Block {
        pos: Pos::new(50, 0, 0),
        name: "minecraft:obsidian".into(),
        properties: Default::default(),
    });
    assert!(
        fmdb_native::simulation::classify(&launch, 100).is_err(),
        "a moving subassembly cannot leave a stationary launch block behind"
    );
}
