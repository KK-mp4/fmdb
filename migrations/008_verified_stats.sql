-- Verification covers more than movement: `verified` maps each verified stat to the engines that confirm it
-- (see crates/fmdb-native/src/stats.rs), e.g. {"movement_modes":["Java 1.12.2 (Xcom C++)", ...]}.
-- The 007 list was the movement verification. The new stats stay empty until the machine is imported again
-- (engines_revision changes with the code, so the next `fmdb import` does it).
ALTER TABLE flying_machines RENAME COLUMN verified_movement TO verified;
UPDATE flying_machines
SET verified = json_object('movement_modes', json(COALESCE(verified, '[]')));
UPDATE archive_meta SET value = '8' WHERE key = 'schema_version';
PRAGMA user_version = 8;
