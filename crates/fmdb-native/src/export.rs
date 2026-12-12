use crate::schematic::{decode_archive, is_copper_bulb, normalized_blocks};
use anyhow::{bail, ensure, Context, Result};
use nucleation::{
    formats::{
        litematic,
        schematic::{self, SchematicVersion},
    },
    UniversalSchematic,
};

pub const TARGETS: &[(&str, i32)] = &[
    ("1.12.2", 1343),
    ("1.13.2", 1631),
    ("1.14.4", 1976),
    ("1.15.2", 2230),
    ("1.16.5", 2586),
    ("1.17.1", 2730),
    ("1.18.2", 2975),
    ("1.19.4", 3337),
    ("1.20.4", 3700),
    ("1.20.6", 3839),
    ("1.21.4", 4189),
];
// 1.20.4 is the first listed export target with copper bulbs.
const FIRST_COPPER_BULB_TARGET: i32 = 3700;

pub fn verified_export(
    source: &UniversalSchematic,
    version: &str,
    format: &str,
) -> Result<Vec<u8>> {
    let (_, data_version) = TARGETS
        .iter()
        .find(|(v, _)| *v == version)
        .context("unsupported Minecraft target version")?;
    ensure!(
        ["litematic", "schem"].contains(&format),
        "supported export formats are litematic and schem"
    );
    ensure!(
        format != "schem" || *data_version >= 1631,
        "Sponge v2 .schem is not offered for Minecraft 1.12.2"
    );
    ensure!(
        *data_version >= FIRST_COPPER_BULB_TARGET
            || !source.get_all_regions().values().any(|region| {
                region.get_palette().iter().any(|state| is_copper_bulb(&state.name))
            }),
        "copper bulbs require Minecraft 1.20.3 or newer"
    );
    let mut target = source.clone();
    let report = target.convert_to_data_version(*data_version);
    ensure!(
        report.loss_count() == 0,
        "lossy conversion to {version}: {}",
        report.summary()
    );
    target.metadata.created = Some(0);
    target.metadata.modified = Some(0);
    let bytes = match format {
        "litematic" => litematic::to_litematic(&target)?,
        "schem" => schematic::to_schematic_version(&target, SchematicVersion::V2)?,
        _ => bail!("unsupported format"),
    };
    let (_, mut readback) = decode_archive(&bytes)?;
    readback.convert_to_canonical();
    ensure!(
        normalized_blocks(&readback)? == normalized_blocks(source)?,
        "{version}/{format} round trip changed normalized blocks or states"
    );
    ensure!(
        crate::entities::extract(&readback)? == crate::entities::extract(source)?,
        "{version}/{format} round trip changed entities"
    );
    Ok(bytes)
}
