ALTER TABLE flying_machines ADD COLUMN optimization_json TEXT
    CHECK(optimization_json IS NULL OR json_valid(optimization_json));
ALTER TABLE flying_machines ADD COLUMN optimized_ir BLOB;
