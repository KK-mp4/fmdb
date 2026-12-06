ALTER TABLE flying_machines ADD COLUMN assumed_mcje_version_support TEXT
    CHECK(assumed_mcje_version_support IN ('Beta 1.7+', '1.5+', '1.8+', '1.11+', '1.12+', '1.13+', '1.15+'));

UPDATE archive_meta SET value = '2' WHERE key = 'schema_version';
PRAGMA user_version = 2;
