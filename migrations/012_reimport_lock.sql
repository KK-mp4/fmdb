ALTER TABLE flying_machines ADD COLUMN reimport_locked INTEGER NOT NULL DEFAULT 0
    CHECK(reimport_locked IN (0, 1));

UPDATE archive_meta SET value = '12' WHERE key = 'schema_version';
PRAGMA user_version = 12;
