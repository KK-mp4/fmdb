CREATE TABLE open_problems (
    id INTEGER PRIMARY KEY CHECK(id > 0),
    solved INTEGER NOT NULL DEFAULT 0 CHECK(solved IN (0, 1)),
    difficulty INTEGER NOT NULL CHECK(difficulty BETWEEN 0 AND 100)
) STRICT;

INSERT INTO open_problems (id, solved, difficulty) VALUES
    (1, 0, 100),
    (2, 1, 100),
    (3, 0, 80),
    (4, 0, 60),
    (5, 0, 70),
    (6, 0, 15),
    (7, 0, 90),
    (8, 0, 100),
    (9, 0, 80),
    (10, 0, 30),
    (11, 0, 70);

UPDATE archive_meta SET value = '11' WHERE key = 'schema_version';
PRAGMA user_version = 11;
