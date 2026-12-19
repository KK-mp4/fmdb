CREATE TABLE mcje_versions (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    release_date TEXT NOT NULL,
    release_order INTEGER NOT NULL,
    on_timeline INTEGER NOT NULL CHECK(on_timeline IN (0, 1))
) STRICT;

CREATE TABLE mcje_functional_blocks (
    block_id TEXT PRIMARY KEY,
    introduced_version_id TEXT NOT NULL REFERENCES mcje_versions(id),
    modeled_since_version_id TEXT NOT NULL REFERENCES mcje_versions(id)
) STRICT;

ALTER TABLE flying_machines ADD COLUMN assumed_min_mcje_version_id TEXT REFERENCES mcje_versions(id);

CREATE TABLE machine_version_checks (
    machine_id INTEGER NOT NULL REFERENCES flying_machines(id) ON DELETE CASCADE,
    optimized INTEGER NOT NULL CHECK(optimized IN (0, 1)),
    checks_json TEXT NOT NULL CHECK(json_valid(checks_json)),
    PRIMARY KEY (machine_id, optimized)
) STRICT, WITHOUT ROWID;
