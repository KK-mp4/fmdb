use crate::{export::verified_export, schematic, simulation};
use anyhow::{anyhow, ensure, Context, Result};
use fmdb_core::{AssumedMcjeVersionSupport, Block, Machine, MovementMode, PaletteEntry};
use nucleation::{formats::snapshot::to_snapshot, UniversalSchematic};
use serde::{Deserialize, Serialize};
use std::{
    collections::BTreeSet,
    path::{Path, PathBuf},
};
use time::{format_description::well_known::Rfc3339, macros::format_description, OffsetDateTime};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(untagged)]
pub enum AuthorInput {
    Username(String),
    Profile(AuthorProfile),
}
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(deny_unknown_fields)]
pub struct AuthorProfile {
    pub dc_username: String,
}
#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
#[serde(deny_unknown_fields)]
pub struct Metadata {
    #[serde(default)]
    pub authors: Vec<AuthorInput>,
    pub creation_date: Option<String>,
    pub source_url: Option<String>,
}
impl Metadata {
    pub fn usernames(&self) -> Result<Vec<String>> {
        let mut seen = BTreeSet::new();
        let mut names = Vec::new();
        for author in &self.authors {
            let name = match author {
                AuthorInput::Username(x) => x,
                AuthorInput::Profile(x) => &x.dc_username,
            };
            ensure!(
                !name.is_empty()
                    && name.len() <= 64
                    && name.trim() == name
                    && !name.chars().any(char::is_control),
                "invalid Discord username"
            );
            if seen.insert(name.clone()) {
                names.push(name.clone());
            }
        }
        Ok(names)
    }
    pub fn timestamp(&self) -> Result<Option<i64>> {
        self.creation_date.as_ref().map(|s| {
            let legacy=format_description!("[year]-[month]-[day] [hour]:[minute]:[second][offset_hour sign:mandatory]:[offset_minute]");
            let date=OffsetDateTime::parse(s,&Rfc3339).or_else(|_|OffsetDateTime::parse(s,legacy))
                .with_context(||format!("invalid creation_date {s:?}; include a timezone offset"))?;
            Ok(date.unix_timestamp())
        }).transpose()
    }
    pub fn validate(&self) -> Result<()> {
        self.usernames()?;
        self.timestamp()?;
        if let Some(url) = &self.source_url {
            let url = reqwest::Url::parse(url).context("invalid source_url")?;
            ensure!(
                ["http", "https"].contains(&url.scheme()) && url.host_str().is_some(),
                "source_url must be an http(s) URL"
            );
        }
        Ok(())
    }
}

pub struct Prepared {
    pub original: Vec<u8>,
    pub original_filename: String,
    pub original_format: String,
    pub original_sha256: String,
    pub source_data_version: Option<i32>,
    pub assumed_mcje_version_support: AssumedMcjeVersionSupport,
    pub name: String,
    pub metadata: Metadata,
    pub source_path: String,
    pub blocks: Vec<Block>,
    pub dimensions: [u32; 3],
    pub palette: Vec<PaletteEntry>,
    pub modes: Vec<MovementMode>,
    pub ir: Vec<u8>,
    pub schematic: UniversalSchematic,
    pub viewer: Vec<u8>,
}

pub fn sources(directory: &Path) -> Result<Vec<PathBuf>> {
    ensure!(
        directory.is_dir(),
        "input directory does not exist: {}",
        directory.display()
    );
    let mut files = Vec::new();
    for entry in walkdir::WalkDir::new(directory).follow_links(false) {
        let entry = entry?;
        if !entry.file_type().is_file() {
            continue;
        }
        let ext = entry
            .path()
            .extension()
            .and_then(|x| x.to_str())
            .unwrap_or("")
            .to_ascii_lowercase();
        if ["schematic", "schem", "litematic"].contains(&ext.as_str()) {
            files.push(entry.into_path());
        }
    }
    files.sort();
    Ok(files)
}

pub fn prepare(path: &Path, root: &Path, max_ticks: u32) -> Result<Prepared> {
    ensure!(
        std::fs::metadata(path)?.len() <= 16 * 1024 * 1024,
        "input exceeds 16 MiB"
    );
    let original = std::fs::read(path)?;
    let sidecar = path.with_extension("json");
    let metadata: Metadata = if sidecar.exists() {
        ensure!(
            std::fs::metadata(&sidecar)?.len() <= 64 * 1024,
            "metadata exceeds 64 KiB"
        );
        serde_json::from_slice(&std::fs::read(&sidecar)?)
            .with_context(|| format!("parse {}", sidecar.display()))?
    } else {
        Metadata::default()
    };
    metadata.validate()?;
    let original_filename = path
        .file_name()
        .and_then(|s| s.to_str())
        .context("input filename must be UTF-8")?
        .to_owned();
    let original_format = path
        .extension()
        .and_then(|x| x.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    let (detected, mut input) = schematic::decode(&original)?;
    let source_data_version = if detected == "classic_schematic" {
        None
    } else {
        input
            .metadata
            .source_data_version
            .or(input.metadata.mc_version)
    };
    input.convert_to_canonical();
    let source_blocks = schematic::extract(&input)?;
    let assumed_mcje_version_support = schematic::assumed_mcje_version_support(&source_blocks);
    let mut blocks = schematic::normalize_blocks(source_blocks).with_context(|| {
        format!(
            "normalize source with assumed MCJE version support {}",
            assumed_mcje_version_support.as_str()
        )
    })?;
    let dimensions = schematic::rebase(&mut blocks)?;
    let schematic = schematic::to_schematic(&blocks, &path.file_stem().unwrap().to_string_lossy());
    let mut legacy = schematic.clone();
    let losses = legacy.convert_to_data_version(1343);
    ensure!(
        losses.loss_count() == 0,
        "1.12.2 normalization conversion lost data: {}",
        losses.summary()
    );
    for block in &blocks {
        simulation::legacy_state(block)?;
    }
    let modes = simulation::classify(&blocks, max_ticks)?;
    let name = fmdb_core::machine_name(&modes);
    let ir = to_snapshot(&schematic)?;
    let viewer = verified_export(&schematic, fmdb_core::VIEWER_MC_VERSION, "litematic")
        .context("prepare renderer interchange")?;
    Ok(Prepared {
        original_sha256: crate::sha256(&original),
        original,
        original_filename,
        original_format,
        source_data_version,
        assumed_mcje_version_support,
        name,
        metadata,
        source_path: path
            .strip_prefix(root)
            .unwrap_or(path)
            .to_string_lossy()
            .replace('\\', "/"),
        palette: schematic::palette(&blocks),
        blocks,
        dimensions,
        modes,
        ir,
        schematic,
        viewer,
    })
}

pub fn semantic_machine(machine: &Machine) -> Result<serde_json::Value> {
    let mut value = serde_json::to_value(machine)?;
    // Generated paths and available downloads do not define the source record.
    for key in ["thumbnail_url", "viewer_url", "original_url", "exports"] {
        value
            .as_object_mut()
            .ok_or_else(|| anyhow!("machine object"))?
            .remove(key);
    }
    Ok(value)
}

#[derive(Debug, Default, Serialize)]
pub struct ImportReport {
    pub imported: usize,
    pub failed: Vec<ImportFailure>,
    pub hashes: Vec<String>,
}
#[derive(Debug, Serialize)]
pub struct ImportFailure {
    pub path: String,
    pub error: String,
}

pub fn import_directory(
    archive: &mut crate::archive::Archive,
    directory: &Path,
    max_ticks: u32,
) -> Result<ImportReport> {
    let mut report = ImportReport::default();
    let mut seen = BTreeSet::new();
    for path in sources(directory)? {
        let result = (|| -> Result<String> {
            let prepared = prepare(&path, directory, max_ticks)?;
            ensure!(
                seen.insert(prepared.original_sha256.clone()),
                "duplicate source bytes in import directory"
            );
            let cached = archive
                .by_hash(&prepared.original_sha256)?
                .map(|id| archive.blobs(id))
                .transpose()?;
            let thumbnail = if let Some(existing) = cached.filter(|b| {
                b.pipeline_revision == crate::archive::pipeline_revision()
                    && b.viewer == prepared.viewer
            }) {
                crate::archive::validate_thumbnail(&existing.isometric)?;
                existing.isometric
            } else {
                crate::site::render_thumbnail(&prepared.viewer)?
            };
            let id = archive.put(&prepared, &thumbnail, max_ticks)?;
            eprintln!(
                "imported #{id}: {} ({} blocks, {} movement modes)",
                path.display(),
                prepared.blocks.len(),
                prepared.modes.len()
            );
            Ok(prepared.original_sha256)
        })();
        match result {
            Ok(hash) => {
                report.imported += 1;
                report.hashes.push(hash);
            }
            Err(error) => {
                eprintln!("rejected {}: {error:#}", path.display());
                report.failed.push(ImportFailure {
                    path: path.display().to_string(),
                    error: format!("{error:#}"),
                });
            }
        }
    }
    Ok(report)
}

pub fn verify(archive: &crate::archive::Archive, directory: &Path, render: bool) -> Result<()> {
    let catalog = archive.catalog()?;
    let mut matched = BTreeSet::new();
    for path in sources(directory)? {
        let bytes = std::fs::read(&path)?;
        let hash = crate::sha256(&bytes);
        ensure!(
            matched.insert(hash.clone()),
            "duplicate source bytes: {}",
            path.display()
        );
        let machine = catalog
            .machines
            .iter()
            .find(|m| m.original_sha256 == hash)
            .with_context(|| format!("source missing from database: {}", path.display()))?;
        let blobs = archive.blobs(machine.id)?;
        let prepared = prepare(&path, directory, blobs.max_ticks)
            .with_context(|| format!("verify {}", path.display()))?;
        ensure!(blobs.original == bytes, "original BLOB differs from source");
        ensure!(
            blobs.source_path == prepared.source_path,
            "source path changed; reimport {}",
            path.display()
        );
        ensure!(
            blobs.pipeline_revision == crate::archive::pipeline_revision(),
            "generation pipeline changed; reimport {}",
            path.display()
        );
        ensure!(
            machine.name == prepared.name
                && machine.original_filename == prepared.original_filename
                && machine.original_format == prepared.original_format,
            "filename/display metadata mismatch"
        );
        ensure!(
            machine.source_data_version == prepared.source_data_version
                && machine.creation_date == prepared.metadata.timestamp()?
                && machine.source_url == prepared.metadata.source_url,
            "source metadata mismatch"
        );
        let authors: Vec<_> = machine
            .authors
            .iter()
            .map(|a| a.dc_username.clone())
            .collect();
        ensure!(
            authors == prepared.metadata.usernames()?,
            "author metadata mismatch"
        );
        ensure!(
            serde_json::from_str::<Metadata>(&blobs.metadata)? == prepared.metadata,
            "sidecar metadata mismatch"
        );
        ensure!(
            [machine.size_x, machine.size_y, machine.size_z] == prepared.dimensions
                && machine.block_count as usize == prepared.blocks.len(),
            "size/count mismatch"
        );
        ensure!(
            machine.block_palette == prepared.palette && machine.movement_modes == prepared.modes,
            "computed statistics mismatch"
        );
        ensure!(
            machine.assumed_mcje_version_support == Some(prepared.assumed_mcje_version_support),
            "assumed MCJE version support mismatch"
        );
        ensure!(
            blobs.ir == prepared.ir && blobs.viewer == prepared.viewer,
            "intermediate/viewer data mismatch"
        );
        crate::archive::validate_thumbnail(&blobs.isometric)?;
        if render {
            let regenerated = crate::site::render_thumbnail(&prepared.viewer)?;
            let old =
                image::load_from_memory_with_format(&blobs.isometric, image::ImageFormat::WebP)?
                    .to_rgb8();
            let new = image::load_from_memory_with_format(&regenerated, image::ImageFormat::WebP)?
                .to_rgb8();
            let difference: f64 = old
                .as_raw()
                .iter()
                .zip(new.as_raw())
                .map(|(&a, &b)| f64::from(a.abs_diff(b)))
                .sum::<f64>()
                / old.as_raw().len() as f64;
            ensure!(difference<=1.0,"thumbnail pixels differ from regenerated image (mean channel error {difference:.3})");
        }
    }
    ensure!(
        matched.len() == catalog.machines.len(),
        "database contains records without source files; run sync after intentional removals"
    );
    let integrity: String = archive
        .connection
        .query_row("PRAGMA integrity_check", [], |r| r.get(0))?;
    ensure!(integrity == "ok", "SQLite integrity check: {integrity}");
    println!("Verified {} archive records against sources", matched.len());
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn sidecar_formats_and_dates() {
        let a:Metadata=serde_json::from_str(r#"{"authors":[{"dc_username":"skyepk"},"skyepk"],"creation_date":"2022-04-24 04:17:00+03:00"}"#).unwrap();
        a.validate().unwrap();
        assert_eq!(a.usernames().unwrap(), vec!["skyepk"]);
        let b: Metadata =
            serde_json::from_str(r#"{"creation_date":"2022-04-24T01:17:00Z"}"#).unwrap();
        assert_eq!(a.timestamp().unwrap(), b.timestamp().unwrap());
        assert!(serde_json::from_str::<Metadata>(r#"{"author":[]}"#).is_err());
        assert!(serde_json::from_str::<Metadata>(r#"{"name":"custom"}"#).is_err());
    }
}
