use anyhow::Result;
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
    root.join("catalog").join(archive.blobs(id).unwrap().source_path)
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
            assert!(m.cycle_gt > 0);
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
    let p = import::prepare(
        &catalog_source(45),
        &root,
        6000,
    )?;
    assert_eq!(p.modes.len(), 2);
    for mode in &p.modes {
        assert_eq!(mode.pinhole_size, Some(19));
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
                .any(|m| (m.x, m.y, m.z, m.cycle_gt) == (0, 1, 0, period)),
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
        "minecraft:stone"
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
            "minecraft:stone"
        );
    }
    for color in [
        "white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
        "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black",
    ] {
        let plain = schematic::normalize(block(&format!("{color}_terracotta"))).unwrap();
        assert_eq!(plain.name, "minecraft:stone");
        assert!(plain.properties.is_empty());
        for facing in ["north", "east", "south", "west"] {
            let mut glazed = block(&format!("{color}_glazed_terracotta"));
            glazed.properties.insert("facing".into(), facing.into());
            let normalized = schematic::normalize(glazed).unwrap();
            assert_eq!(normalized.name, "minecraft:cyan_glazed_terracotta");
            assert_eq!(normalized.properties["facing"], facing);
            fmdb_native::simulation::legacy_state(&normalized).unwrap();
        }
    }
    for name in [
        "piston",
        "observer",
        "redstone_block",
        "slime_block",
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
        "sand",
        "red_sand",
        "gravel",
        "honey_block",
        "redstone_wire",
    ] {
        assert!(schematic::normalize(block(name)).is_err(), "{name}");
    }
    let mut wet = block("oak_slab");
    wet.properties.insert("waterlogged".into(), "true".into());
    assert!(schematic::normalize(wet).is_err());
    assert_eq!(
        schematic::normalize(block("oak_trapdoor")).unwrap().name,
        "minecraft:iron_trapdoor"
    );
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
        .any(|b| b.pos == Pos::new(0, 0, 1) && b.name == "minecraft:stone"));
    verified_export(&terracotta.schematic, "1.12.2", "litematic")?;

    source.set_block(
        4,
        0,
        1,
        &nucleation::BlockState::new("minecraft:mossy_cobblestone_wall"),
    );
    let imported = prepare(&source)?;
    assert_eq!(
        imported.assumed_mcje_version_support,
        AssumedMcjeVersionSupport::V1_13
    );
    assert!(imported.blocks.iter().any(|b| b.name == "minecraft:glass"));

    source.set_block(
        4,
        0,
        1,
        &nucleation::BlockState::new("minecraft:honey_block"),
    );
    let Err(error) = prepare(&source) else {
        panic!("the 1.12.2 simulator accepted honey")
    };
    assert!(format!("{error:#}").contains("assumed MCJE version support 1.15+"));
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
    let mut sidecar = temp.path().join(archive.blobs(id)?.source_path).with_extension("json");
    let before = archive.connection.total_changes();
    let unchanged = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!(unchanged.unchanged, 1);
    assert_eq!(archive.connection.total_changes(), before);
    assert_eq!(unchanged.hashes, vec![machine.original_sha256]);
    archive.prune_to(&unchanged.hashes)?;

    std::fs::write(
        &sidecar,
        r#"{"designers":["updated.designer"],"creation_date":"2022-04-24T01:17:00Z","source_url":"https://example.com/engine"}"#,
    )?;
    let updated = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert!(updated.failed.is_empty());
    assert_eq!((updated.imported, updated.metadata_updated), (0, 1));
    assert_eq!(updated.relocated, 1);
    sidecar = temp.path().join(archive.blobs(id)?.source_path).with_extension("json");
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

    let before = archive.connection.total_changes();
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
    let profiles = r#"{"designers":[{"dc_username":"engine","dc_user_id":"123456789012345678"},
            {"dc_name":"Engine on Discord"},{"mc_name":"EngineMC"},{"dc_user_id":"123456789012345678"},
            {"youtube_name":"Engine on YouTube"},{"youtube_username":"@engine"},
            {"youtube_name":"Another creator"}]}"#;
    std::fs::write(&sidecar, profiles)?;
    let report = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert!(report.failed.is_empty());
    assert_eq!(report.metadata_updated, 1);
    sidecar = temp.path().join(archive.blobs(archive.catalog()?.machines[0].id)?.source_path).with_extension("json");
    let catalog = archive.catalog()?;
    let designers = &catalog.machines[0].designers;
    assert_eq!(designers.len(), 2);
    assert_eq!(designers[0].id, 7);
    assert_eq!(designers[0].youtube_username.as_deref(), Some("@engine"));
    assert_eq!(
        designers[0].dc_user_id.as_deref(),
        Some("123456789012345678")
    );
    assert_eq!(
        designers[1].youtube_name.as_deref(),
        Some("Another creator")
    );
    assert_eq!(designers[1].dc_username, None);
    import::verify(&archive, temp.path(), false)?;

    std::fs::write(
        &sidecar,
        r#"{"designers":[{"mc_name":"EngineMC","youtube_name":"Another creator"}]}"#,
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
