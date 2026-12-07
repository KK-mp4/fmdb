ALTER TABLE flying_machines ADD COLUMN metadata_sha256 TEXT
    CHECK(length(metadata_sha256) IN (0, 64));

UPDATE archive_meta SET value = '4' WHERE key = 'schema_version';
PRAGMA user_version = 4;
