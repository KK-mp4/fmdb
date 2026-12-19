use anyhow::Result;
use fmdb_native::{archive::Archive, import};
use std::{fs, path::Path, process::Command};

fn write_source(root: &Path) -> Result<std::path::PathBuf> {
    fs::create_dir_all(root)?;
    let path = root.join("intake.schematic");
    fs::copy(
        fmdb_native::project_root().join("schemas/test_engine_2.schematic"),
        &path,
    )?;
    fs::write(
        path.with_extension("json"),
        br#"{"designers":[{"mc_name":"Jane/Builder:*"}]}"#,
    )?;
    Ok(path)
}

fn seed(archive: &mut Archive, root: &Path, path: &Path) -> Result<i64> {
    let prepared = import::prepare(path, root, 6000)?;
    let mut image = Vec::new();
    let pixels = image::RgbImage::from_fn(640, 480, |x, y| {
        image::Rgb([(x % 256) as u8, (y % 256) as u8, 64])
    });
    image::codecs::webp::WebPEncoder::new_lossless(&mut image).encode(
        pixels.as_raw(),
        640,
        480,
        image::ExtendedColorType::Rgb8,
    )?;
    archive.put(&prepared, &image, 6000)
}

#[test]
fn optimized_multidirectional_import_asks_for_an_in_game_turning_test() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let catalog = temp.path().join("catalog");
    fs::create_dir(&catalog)?;
    fs::copy(
        fmdb_native::project_root().join("catalog/1.11/bidirectional/Bidirectional Horizontal 2 blocks per s by Dryhb [FM-48].litematic"),
        catalog.join("engine.litematic"),
    )?;
    let database = temp.path().join("archive.sqlite3");
    let output = Command::new(env!("CARGO_BIN_EXE_fmdb"))
        .arg("--db")
        .arg(&database)
        .args(["--jobs", "2", "import"])
        .arg(&catalog)
        .output()?;
    let stderr = String::from_utf8_lossy(&output.stderr);
    assert!(output.status.success(), "{stderr}");
    assert!(stderr.contains("2 flight directions. Download the optimized export and test stopping and turning during flight in Minecraft."), "{stderr}");
    Ok(())
}

#[test]
fn new_import_moves_source_and_sidecar_after_preparation_and_remains_stable() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let source = write_source(temp.path())?;
    let original = fs::read(&source)?;
    let metadata = fs::read(source.with_extension("json"))?;
    let mut archive = Archive::memory()?;
    let report = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert!(report.failed.is_empty(), "{:?}", report.failed);
    assert_eq!((report.imported, report.relocated), (1, 1));
    let machine = archive.catalog()?.machines.remove(0);
    let path = temp.path().join(archive.blobs(machine.id)?.source_path);
    assert_eq!(
        path.parent().unwrap(),
        temp.path().join("1.11/bidirectional")
    );
    assert!(path
        .file_name()
        .unwrap()
        .to_string_lossy()
        .contains("by Jane_Builder__ [FM-"));
    assert_eq!(fs::read(&path)?, original);
    assert_eq!(fs::read(path.with_extension("json"))?, metadata);
    assert!(!source.exists());
    assert!(!source.with_extension("json").exists());
    assert_eq!(machine.original_filename, "intake.schematic");
    let changes = archive.connection.total_changes();
    let again = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!((again.unchanged, again.relocated), (1, 0));
    assert_eq!(archive.connection.total_changes(), changes);
    assert_eq!(archive.catalog()?.machines[0], machine);
    import::verify(&archive, temp.path(), false)?;
    Ok(())
}

#[test]
fn reimport_lock_preserves_saved_results_and_checks_source_metadata() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = write_source(temp.path())?;
    let mut archive = Archive::memory()?;
    let id = seed(&mut archive, temp.path(), &path)?;
    archive.connection.execute(
        "UPDATE flying_machines SET reimport_locked=1, pipeline_revision='previous' WHERE id=?1",
        [id],
    )?;
    let before_machine = archive.catalog()?.machines.remove(0);
    archive.connection.execute("DELETE FROM machine_version_checks WHERE machine_id=?1", [id])?;
    let before = archive.blobs(id)?;

    let report = import::import_directory(&mut archive, temp.path(), 1)?;
    assert!(report.failed.is_empty(), "{:?}", report.failed);
    assert_eq!((report.unchanged, report.relocated), (1, 1));
    assert_eq!(archive.catalog()?.machines.remove(0), before_machine);
    let checks: String = archive.connection.query_row(
        "SELECT checks_json FROM machine_version_checks WHERE machine_id=?1 AND optimized=0",
        [id], |row| row.get(0),
    )?;
    let checks: fmdb_core::VersionChecks = serde_json::from_str(&checks)?;
    assert_eq!(checks.max_ticks, before.max_ticks);
    assert!(checks.engines.contains_key("xcom-1.12.2"));
    assert!(checks.engines.contains_key("dryhb-1.12.2"));
    let organized = archive.blobs(id)?;
    assert!(organized.reimport_locked);
    assert_eq!(organized.max_ticks, before.max_ticks);
    assert_eq!(organized.pipeline_revision, before.pipeline_revision);
    assert_eq!(organized.ir, before.ir);
    assert_eq!(organized.viewer, before.viewer);
    assert_eq!(organized.isometric, before.isometric);

    let sidecar = temp
        .path()
        .join(&organized.source_path)
        .with_extension("json");
    fs::write(
        &sidecar,
        br#"{"designers":[{"mc_name":"Jane/Builder:*"}],"source_url":"https://example.com/engine"}"#,
    )?;
    let report = import::import_directory(&mut archive, temp.path(), 1)?;
    assert_eq!(report.metadata_updated, 1);
    import::verify(&archive, temp.path(), false)?;

    fs::write(
        &sidecar,
        br#"{"starting_sequence":[{"tick":0,"action":"update","pos":[0,0,0]}]}"#,
    )?;
    let report = import::import_directory(&mut archive, temp.path(), 1)?;
    assert_eq!(report.failed.len(), 1);
    assert!(report.failed[0]
        .error
        .contains("before changing its starting_sequence"));
    assert!(import::verify(&archive, temp.path(), false).is_err());
    assert!(archive.blobs(id)?.reimport_locked);
    Ok(())
}

#[test]
fn failed_sync_restores_source_pairs_and_keeps_database_bytes() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let root = temp.path().join("catalog");
    let source = write_source(&root)?;
    let database = temp.path().join("archive.sqlite3");
    let mut archive = Archive::open(&database)?;
    let id = seed(&mut archive, &root, &source)?;
    drop(archive);
    let original_db = fs::read(&database)?;
    let original = fs::read(&source)?;
    let sidecar = fs::read(source.with_extension("json"))?;
    let bad = root.join("z-invalid.schematic");
    fs::write(&bad, b"not NBT")?;
    let run = || {
        Command::new(env!("CARGO_BIN_EXE_fmdb"))
            .arg("--db")
            .arg(&database)
            .arg("sync")
            .arg(&root)
            .output()
    };
    let failed = run()?;
    assert!(!failed.status.success());
    assert_eq!(fs::read(&database)?, original_db);
    assert_eq!(fs::read(&source)?, original);
    assert_eq!(fs::read(source.with_extension("json"))?, sidecar);
    assert_eq!(import::sources(&root)?.len(), 2);
    fs::remove_file(bad)?;
    let passed = run()?;
    assert!(
        passed.status.success(),
        "{}",
        String::from_utf8_lossy(&passed.stderr)
    );
    let archive = Archive::read_only(&database)?;
    assert_eq!(archive.catalog()?.machines[0].id, id);
    assert!(root.join(archive.blobs(id)?.source_path).exists());
    assert!(!source.exists());
    drop(archive);
    let unchanged = run()?;
    assert!(
        unchanged.status.success(),
        "{}",
        String::from_utf8_lossy(&unchanged.stderr)
    );
    assert!(String::from_utf8_lossy(&unchanged.stdout).contains("0 relocated"));
    Ok(())
}

#[test]
fn source_path_database_failure_restores_files_and_metadata() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = write_source(temp.path())?;
    let mut archive = Archive::memory()?;
    let id = seed(&mut archive, temp.path(), &path)?;
    let before = archive.catalog()?;
    archive.connection.execute_batch(
        "CREATE TRIGGER reject_move BEFORE UPDATE OF source_path ON flying_machines
         BEGIN SELECT RAISE(ABORT, 'test source path rejection'); END;",
    )?;
    let report = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!(report.failed.len(), 1);
    assert!(path.exists());
    assert!(path.with_extension("json").exists());
    assert_eq!(import::sources(temp.path())?, vec![path]);
    assert_eq!(archive.blobs(id)?.source_path, "intake.schematic");
    assert_eq!(archive.catalog()?, before);
    Ok(())
}

#[test]
fn existing_destination_files_are_never_overwritten() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = write_source(temp.path())?;
    let mut archive = Archive::memory()?;
    let id = seed(&mut archive, temp.path(), &path)?;
    // Inspect the proposed path in an isolated staging archive, then restore it.
    let pending = import::stage_directory(&mut archive, temp.path(), 6000)?;
    let target = temp.path().join(archive.blobs(id)?.source_path);
    drop(pending);
    archive.connection.execute(
        "UPDATE flying_machines SET source_path='intake.schematic' WHERE id=?1",
        [id],
    )?;
    for collision in [&target, &target.with_extension("json")] {
        fs::write(collision, b"keep this file")?;
        let report = import::import_directory(&mut archive, temp.path(), 6000)?;
        assert!(!report.failed.is_empty());
        assert_eq!(fs::read(collision)?, b"keep this file");
        assert!(path.exists());
        assert!(path.with_extension("json").exists());
        assert_eq!(archive.blobs(id)?.source_path, "intake.schematic");
        fs::remove_file(collision)?;
    }
    Ok(())
}

#[test]
fn shared_sidecars_are_rejected_before_any_moves() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = write_source(temp.path())?;
    fs::copy(&path, path.with_extension("schem"))?;
    let mut archive = Archive::memory()?;
    let report = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!(report.failed.len(), 2);
    assert!(report
        .failed
        .iter()
        .all(|f| f.error.contains("shared by multiple source files")));
    assert_eq!(report.relocated, 0);
    assert!(archive.catalog()?.machines.is_empty());
    assert!(path.exists());
    assert!(path.with_extension("schem").exists());
    assert!(path.with_extension("json").exists());
    Ok(())
}

#[cfg(windows)]
#[test]
fn shared_sidecars_are_detected_across_windows_filename_casing() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = write_source(temp.path())?;
    let other = temp.path().join("INTAKE.schem");
    fs::copy(&path, &other)?;
    let mut archive = Archive::memory()?;
    let report = import::import_directory(&mut archive, temp.path(), 6000)?;
    assert_eq!(report.failed.len(), 2);
    assert!(report
        .failed
        .iter()
        .all(|f| f.error.contains("shared by multiple source files")));
    assert!(path.exists() && other.exists() && path.with_extension("json").exists());
    Ok(())
}
