use anyhow::Result;
use fmdb_native::archive::Archive;

#[test]
fn problem_metadata_migrates_and_preserves_edits_on_reopen() -> Result<()> {
    let temp = tempfile::tempdir()?;
    let path = temp.path().join("archive.sqlite3");
    let archive = Archive::open(&path)?;
    let current_schema_version =
        archive
            .connection
            .pragma_query_value(None, "user_version", |row| row.get::<_, i32>(0))?;
    // Recreate the schema before open problem metadata was added.
    archive.connection.execute_batch(
        "DROP TABLE open_problems;
         DROP TABLE machine_version_checks;
         ALTER TABLE flying_machines DROP COLUMN assumed_min_mcje_version_id;
         DROP TABLE mcje_functional_blocks;
         DROP TABLE mcje_versions;
         DROP TABLE optimized_publication;
         ALTER TABLE flying_machines DROP COLUMN optimized_ir;
         ALTER TABLE flying_machines DROP COLUMN optimization_json;
         ALTER TABLE flying_machines DROP COLUMN reimport_locked;
         UPDATE archive_meta SET value = '10' WHERE key = 'schema_version';
         PRAGMA user_version = 10;
         INSERT INTO timeline_events (title, occurred_at) VALUES ('Keep this event', 0);",
    )?;
    drop(archive);

    let archive = Archive::open(&path)?;
    let problems = archive.open_problems()?;
    let difficulties = [100, 100, 80, 60, 70, 15, 90, 100, 80, 30, 70];
    assert_eq!(problems.len(), difficulties.len());
    for (index, (problem, difficulty)) in problems.iter().zip(difficulties).enumerate() {
        assert_eq!(problem.id, index as i64 + 1);
        assert_eq!(problem.solved, index == 1);
        assert_eq!(problem.difficulty, difficulty);
    }
    assert!(archive
        .timeline_events()?
        .iter()
        .any(|event| event.title == "Keep this event"));
    for invalid in ["difficulty = -1", "difficulty = 101", "solved = 2"] {
        assert!(archive
            .connection
            .execute(
                &format!("UPDATE open_problems SET {invalid} WHERE id = 6"),
                []
            )
            .is_err());
    }
    archive.connection.execute(
        "UPDATE open_problems SET solved = 1, difficulty = 12 WHERE id = 6",
        [],
    )?;
    drop(archive);

    // Initialization must not reseed over a maintainer's edits.
    drop(Archive::open(&path)?);
    let archive = Archive::read_only(&path)?;
    let problems = archive.open_problems()?;
    assert!(problems[5].solved);
    assert_eq!(problems[5].difficulty, 12);
    let json = serde_json::to_value(&problems)?;
    assert_eq!(json[5]["solved"], true);
    assert_eq!(
        archive
            .connection
            .pragma_query_value(None, "user_version", |row| row.get::<_, i32>(0))?,
        current_schema_version
    );
    Ok(())
}
