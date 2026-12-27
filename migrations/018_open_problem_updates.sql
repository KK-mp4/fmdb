INSERT INTO open_problems (id, solved, difficulty) VALUES
    (12, 0, 100),
    (13, 0, 70),
    (14, 1, 70),
    (15, 0, 100),
    (16, 0, 90),
    (17, 0, 70),
    (18, 0, 80)
ON CONFLICT(id) DO NOTHING;

-- Problem #3 excludes honey blocks. FM-1967 flies vertically in both directions.
UPDATE open_problems SET solved = 0 WHERE id = 3;
UPDATE open_problems SET solved = 1 WHERE id = 10;
UPDATE open_problems SET difficulty = 70 WHERE id IN (13, 14);

-- The timing proof for #13 predates the goal of constructing the machines.
UPDATE open_problems SET solved = 0 WHERE id = 13;
