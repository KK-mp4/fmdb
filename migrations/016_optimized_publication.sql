CREATE TABLE optimized_publication (
    machine_id INTEGER PRIMARY KEY REFERENCES flying_machines(id) ON DELETE CASCADE,
    stats_json TEXT NOT NULL CHECK(json_valid(stats_json)),
    viewer BLOB NOT NULL,
    isometric BLOB NOT NULL
);
