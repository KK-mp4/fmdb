-- Engines that reproduce a machine's movement: a JSON array of engine labels, NULL until the machine has been checked.
ALTER TABLE flying_machines ADD COLUMN verified_movement TEXT
    CHECK(verified_movement IS NULL OR json_valid(verified_movement));
-- Hash of the engine code that produced verified_movement; a different hash means the check must be repeated.
ALTER TABLE flying_machines ADD COLUMN engines_revision TEXT
    CHECK(engines_revision IS NULL OR length(engines_revision) = 64);

UPDATE archive_meta SET value = '7' WHERE key = 'schema_version';
PRAGMA user_version = 7;
