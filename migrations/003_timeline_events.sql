CREATE TABLE timeline_events (
    id INTEGER PRIMARY KEY,
    title TEXT NOT NULL CHECK(length(trim(title)) > 0),
    occurred_at INTEGER NOT NULL,
    date_precision TEXT NOT NULL DEFAULT 'day' CHECK(
        date_precision = 'day' AND occurred_at % 86400 = 0
        OR date_precision = 'minute' AND occurred_at % 60 = 0
        OR date_precision = 'second'
    ),
    description TEXT,
    source_url TEXT
) STRICT;

INSERT INTO timeline_events(title, occurred_at, date_precision, description, source_url) VALUES
    ('Cave Game first shown', unixepoch('2009-05-13T17:36:00Z'), 'minute',
     'Notch uploads the first public footage at 19:36 Swedish time.',
     'https://minecraft.wiki/w/Cave_game_tech_test'),
    ('Pistons mod released', unixepoch('2011-03-27T18:49:36-05:00'), 'second',
     'Hippoplatimus posts the mod at 18:49:36 UTC−05:00.',
     'https://www.minecraftforum.net/forums/mapping-and-modding-java-edition/minecraft-mods/1272764-1-1-piston-patch-updated-for-1-1'),
    ('Detector rails added', unixepoch('2011-04-19'), 'day',
     'Minecraft Beta 1.5', 'https://minecraft.wiki/w/Java_Edition_Beta_1.5'),
    ('Pistons added', unixepoch('2011-06-30'), 'day',
     'Minecraft Beta 1.7', 'https://minecraft.wiki/w/Java_Edition_Beta_1.7'),
    ('Redstone block added', unixepoch('2013-01-03'), 'day',
     'Minecraft 13w01a (1.5)', 'https://minecraft.wiki/w/13w01a'),
    ('Slime blocks added', unixepoch('2014-01-09'), 'day',
     'Minecraft 14w02a (1.8)', 'https://minecraft.wiki/w/14w02a'),
    ('Glazed terracotta added', unixepoch('2017-02-08'), 'day',
     'Minecraft 17w06a (1.12)', 'https://minecraft.wiki/w/17w06a'),
    ('Pistons can now push note blocks', unixepoch('2017-11-22'), 'day',
     'Minecraft 17w47a (1.13)', 'https://minecraft.wiki/w/17w47a'),
    ('Honey blocks added', unixepoch('2019-10-09'), 'day',
     'Minecraft 19w41a (1.15)', 'https://minecraft.wiki/w/19w41a');

UPDATE archive_meta SET value = '3' WHERE key = 'schema_version';
PRAGMA user_version = 3;
