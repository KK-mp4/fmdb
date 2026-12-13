-- Properties found by analysing blocks (see crates/fmdb-native/src/weather.rs):
-- {"is_lightning_proof": true}; null or missing means undecided.
-- Empty until the machine is imported again.
ALTER TABLE flying_machines ADD COLUMN behavior TEXT
    CHECK(behavior IS NULL OR json_valid(behavior));
UPDATE archive_meta SET value = '15' WHERE key = 'schema_version';
PRAGMA user_version = 15;
