ALTER TABLE authors RENAME TO designers;
ALTER TABLE flying_machines RENAME COLUMN authors TO designers;

ALTER TABLE designers ADD COLUMN dc_user_id TEXT
    CHECK(length(dc_user_id) BETWEEN 1 AND 20 AND dc_user_id NOT GLOB '*[^0-9]*');
CREATE UNIQUE INDEX designers_dc_user_id ON designers(dc_user_id);

UPDATE flying_machines
SET metadata_json = json_remove(
    json_set(metadata_json, '$.designers', json_extract(metadata_json, '$.authors')),
    '$.authors'
)
WHERE json_type(metadata_json, '$.authors') = 'array'
    AND json_type(metadata_json, '$.designers') IS NULL;

UPDATE archive_meta SET value = '6' WHERE key = 'schema_version';
PRAGMA user_version = 6;
