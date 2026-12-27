ALTER TABLE designers ADD COLUMN display_name TEXT;

-- Preserve the existing designer IDs when the corrected sidecars are synced.
UPDATE designers
SET display_name = youtube_name, youtube_name = NULL
WHERE youtube_name IN (
    'GPT-6.3 Astra',
    'Claude Opus 5.5',
    'Claude Opus 5.6',
    'Dominus Zork',
    'Alex_you',
    'error0x00000000',
    'Cubster'
);
