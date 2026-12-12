ALTER TABLE flying_machines RENAME COLUMN assumed_mcje_version_support TO previous_assumed_mcje_version_support;
ALTER TABLE flying_machines ADD COLUMN assumed_mcje_version_support TEXT
    CHECK(assumed_mcje_version_support IN ('Beta 1.7+', '1.5+', '1.8+', '1.11+', '1.12+', '1.13+', '1.15+'));
UPDATE flying_machines
SET assumed_mcje_version_support = previous_assumed_mcje_version_support
WHERE previous_assumed_mcje_version_support IN ('Beta 1.7+', '1.5+', '1.8+', '1.11+', '1.12+', '1.13+', '1.15+');
ALTER TABLE flying_machines DROP COLUMN previous_assumed_mcje_version_support;
