INSERT INTO open_problems (id, solved, difficulty) VALUES
    (19, 0, 65),
    (20, 0, 90),
    (21, 0, 100),
    (22, 0, 90)
ON CONFLICT(id) DO NOTHING;
