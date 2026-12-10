-- What each engine measured for the machine, with the errors of failed activations (see crates/fmdb-native/src/stats.rs):
-- {"Java 1.12.2 (dryhb C)": {"modes": [{"x":1,"y":0,"z":0,"cycle_gt":11,"minimal_push_limit":3,"pinhole_size":2}], "errors": ["..."]}, ...}
-- Empty until the machine is imported again (engines_revision changes with the code, so the next `fmdb import` does it).
ALTER TABLE flying_machines ADD COLUMN engine_results TEXT
    CHECK(engine_results IS NULL OR json_valid(engine_results));
UPDATE archive_meta SET value = '9' WHERE key = 'schema_version';
PRAGMA user_version = 9;
