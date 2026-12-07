ALTER TABLE authors RENAME TO authors_v4;

CREATE TABLE authors (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    dc_username TEXT UNIQUE,
    dc_name TEXT,
    mc_uuid TEXT,
    mc_name TEXT,
    avatar BLOB,
    youtube_name TEXT,
    youtube_username TEXT
) STRICT;

INSERT INTO authors (id, dc_username, dc_name, mc_uuid, mc_name, avatar)
SELECT id, dc_username, dc_name, mc_uuid, mc_name, avatar FROM authors_v4;

UPDATE sqlite_sequence
SET seq = max(seq, coalesce((SELECT seq FROM sqlite_sequence WHERE name = 'authors_v4'), 0))
WHERE name = 'authors';

DROP TABLE authors_v4;

UPDATE archive_meta SET value = '5' WHERE key = 'schema_version';
PRAGMA user_version = 5;
