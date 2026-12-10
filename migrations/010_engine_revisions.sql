-- Every engine result now carries the hash of the engine code that measured it (EngineResult.revision), so a machine is
-- measured again only on the engines whose code changed. The single machine-wide hash is no longer needed.
ALTER TABLE flying_machines DROP COLUMN engines_revision;
UPDATE archive_meta SET value = '10' WHERE key = 'schema_version';
PRAGMA user_version = 10;
