PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS archive_meta (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL
) STRICT;

CREATE TABLE IF NOT EXISTS authors (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    dc_username TEXT NOT NULL UNIQUE,
    dc_name TEXT,
    mc_uuid TEXT,
    mc_name TEXT,
    avatar BLOB
) STRICT;

CREATE TABLE IF NOT EXISTS flying_machines (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT NOT NULL,
    original_filename TEXT NOT NULL,
    original_format TEXT NOT NULL CHECK(original_format IN ('schematic','schem','litematic')),
    original_sha256 TEXT NOT NULL UNIQUE CHECK(length(original_sha256)=64),
    source_path TEXT NOT NULL,
    source_data_version INTEGER,
    original_file BLOB NOT NULL,
    ir BLOB NOT NULL,
    isometric BLOB NOT NULL CHECK(length(isometric)>12),
    viewer BLOB NOT NULL,
    authors BLOB NOT NULL CHECK(json_valid(authors,8)),
    creation_date INTEGER,
    source_url TEXT,
    block_palette BLOB NOT NULL CHECK(json_valid(block_palette,8)),
    movement_modes BLOB NOT NULL CHECK(json_valid(movement_modes,8)),
    size_x INTEGER NOT NULL CHECK(size_x>0),
    size_y INTEGER NOT NULL CHECK(size_y>0),
    size_z INTEGER NOT NULL CHECK(size_z>0),
    block_count INTEGER NOT NULL CHECK(block_count>0),
    metadata_json TEXT NOT NULL CHECK(json_valid(metadata_json)),
    pipeline_revision TEXT NOT NULL,
    max_ticks INTEGER NOT NULL CHECK(max_ticks>0)
) STRICT;

CREATE INDEX IF NOT EXISTS machine_source_path ON flying_machines(source_path);
INSERT OR IGNORE INTO archive_meta(key,value) VALUES ('schema_version','1');
PRAGMA user_version = 1;
