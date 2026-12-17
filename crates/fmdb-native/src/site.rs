mod exports;

use crate::{
    archive::{validate_thumbnail, Archive, OpenProblem, TimelineEvent},
    build_cost,
    starting_sequence::{deserialize_sequences, StartingStep},
    write_atomic,
};
use anyhow::{ensure, Context, Result};
use fmdb_core::{Catalog, Designer, Machine, StatInfo};
use nucleation::formats::snapshot::from_snapshot;
use std::{
    collections::BTreeSet,
    path::{Component, Path},
    process::Command,
};

#[derive(serde::Serialize)]
struct SiteCatalog {
    schema_version: u32,
    machines: Vec<SiteMachine>,
    designers: Vec<Designer>,
    stats: Vec<StatInfo>,
    timeline_events: Vec<TimelineEvent>,
    open_problems: Vec<OpenProblem>,
    /// The model of every engine (`Engine::model`), for the Models page.
    models: Vec<serde_json::Value>,
}

#[derive(serde::Serialize)]
struct SiteMachine {
    #[serde(flatten)]
    machine: Machine,
    catalog_filename: String,
    build_cost: Option<f64>,
    #[serde(skip_serializing_if = "Option::is_none")]
    description: Option<String>,
    #[serde(skip_serializing_if = "Vec::is_empty")]
    starting_sequence: Vec<Vec<StartingStep>>,
}

#[derive(serde::Deserialize)]
struct SiteMachineMetadata {
    description: Option<String>,
    #[serde(default, deserialize_with = "deserialize_sequences")]
    starting_sequence: Vec<Vec<StartingStep>>,
}

#[derive(serde::Deserialize)]
struct PublishedAssets {
    machines: Vec<PublishedMachine>,
    #[serde(default)]
    designers: Vec<PublishedDesigner>,
}

#[derive(serde::Deserialize)]
struct PublishedMachine {
    thumbnail_url: String,
    viewer_url: String,
    original_url: String,
    exports: Vec<PublishedExport>,
    #[serde(alias = "authors")]
    designers: Vec<PublishedDesigner>,
}

#[derive(serde::Deserialize)]
struct PublishedDesigner {
    avatar_url: Option<String>,
}

#[derive(serde::Deserialize)]
struct PublishedExport {
    url: String,
}

pub fn render_thumbnail(viewer: &[u8], block_count: usize) -> Result<Vec<u8>> {
    let temp = tempfile::tempdir()?;
    let input = temp.path().join("machine.litematic");
    let output = temp.path().join("thumbnail.webp");
    std::fs::write(&input, viewer)?;
    let status=Command::new("node").arg(crate::project_root().join("scripts/render.mjs"))
        .arg("--input").arg(&input).arg("--output").arg(&output)
        .arg("--block-count").arg(block_count.to_string()).current_dir(crate::project_root())
        .output().context("launch thumbnail worker (run pnpm install, pnpm assets, and pnpm exec playwright install chromium)")?;
    ensure!(
        status.status.success(),
        "thumbnail rendering failed: {}",
        String::from_utf8_lossy(&status.stderr)
    );
    let bytes = std::fs::read(output)?;
    validate_thumbnail(&bytes)?;
    Ok(bytes)
}

pub fn build(archive: &Archive, output: &Path) -> Result<()> {
    let previous = match std::fs::read(output.join("catalog.json")) {
        Ok(bytes) => catalog_assets(&bytes).context("read previous generated catalog links")?,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => BTreeSet::new(),
        Err(error) => return Err(error.into()),
    };
    let Catalog {
        schema_version,
        machines,
        designers,
        stats,
    } = archive.catalog()?;
    let cache_dir = crate::project_root().join(".cache");
    let pack = std::fs::read(cache_dir.join("assets/vanilla-1.20.4.zip"))
        .context("missing pinned vanilla assets; run pnpm assets")?;
    let lock: serde_json::Value = serde_json::from_slice(&std::fs::read(
        crate::project_root().join("assets.lock.json"),
    )?)?;
    ensure!(
        lock["pack_sha256"].as_str() == Some(crate::sha256(&pack).as_str()),
        "resource pack checksum mismatch"
    );
    write_atomic(&output.join("assets/vanilla-1.20.4.zip"), &pack)?;
    let mut export_cache = exports::ExportCache::open(&cache_dir.join("site-exports.sqlite3"))
        .context("open site export cache")?;
    let mut site_machines = Vec::with_capacity(machines.len());
    for mut machine in machines {
        let blobs = archive.blobs(machine.id)?;
        let catalog_filename = Path::new(&blobs.source_path)
            .file_name()
            .and_then(|name| name.to_str())
            .with_context(|| format!("missing catalog filename for machine {}", machine.id))?
            .to_owned();
        let metadata: SiteMachineMetadata = serde_json::from_str(&blobs.metadata)
            .with_context(|| format!("read metadata for machine {}", machine.id))?;
        ensure!(
            crate::sha256(&blobs.original) == machine.original_sha256,
            "original BLOB checksum mismatch for {}",
            machine.id
        );
        validate_thumbnail(&blobs.isometric)?;
        let folder = output.join("files").join(machine.id.to_string());
        write_atomic(&folder.join("thumbnail.webp"), &blobs.isometric)?;
        write_atomic(&folder.join("viewer.litematic"), &blobs.viewer)?;
        write_atomic(
            &folder.join(format!("original.{}", machine.original_format)),
            &blobs.original,
        )?;
        let schematic = from_snapshot(&blobs.ir)?;
        let build_cost = build_cost::points(&machine.block_palette, &schematic);
        machine.exports = export_cache
            .publish(&machine, &blobs.ir, &schematic, &folder.join("exports"))
            .with_context(|| format!("publish exports for machine {}", machine.id))?;
        site_machines.push(SiteMachine {
            machine,
            catalog_filename,
            build_cost,
            description: metadata.description,
            starting_sequence: metadata.starting_sequence,
        });
    }
    for (id, bytes) in archive.designer_avatars()? {
        ensure!(
            bytes.len() > 12 && &bytes[0..4] == b"RIFF" && &bytes[8..12] == b"WEBP",
            "designer {id} avatar is not WebP"
        );
        write_atomic(&output.join(format!("files/designers/{id}.webp")), &bytes)?;
    }
    let catalog = SiteCatalog {
        schema_version,
        machines: site_machines,
        designers,
        stats,
        timeline_events: archive.timeline_events()?,
        open_problems: archive.open_problems()?,
        models: crate::engine::Engine::ALL.into_iter().map(crate::engine::Engine::model).collect::<Result<_>>()?,
    };
    let catalog_json = serde_json::to_vec_pretty(&catalog)?;
    prune_generated_files(output, &previous, &catalog_assets(&catalog_json)?)?;
    write_atomic(&output.join("catalog.json"), &catalog_json)?;
    write_atomic(
        &output.join("join.txt"),
        include_bytes!("../../../web/join.txt"),
    )?;
    write_atomic(
        &output.join("transformations.json"),
        &serde_json::to_vec_pretty(&fmdb_core::transform::transformations())?,
    )?;
    let status = Command::new("node")
        .arg(crate::project_root().join("scripts/package-source.mjs"))
        .arg(
            output
                .join("source.zip")
                .canonicalize()
                .unwrap_or_else(|_| {
                    std::env::current_dir()
                        .unwrap()
                        .join(output)
                        .join("source.zip")
                }),
        )
        .current_dir(crate::project_root())
        .status()
        .context("package corresponding source")?;
    ensure!(status.success(), "source archive packaging failed");
    println!(
        "Built static archive: {} machines -> {}",
        catalog.machines.len(),
        output.display()
    );
    Ok(())
}

fn catalog_assets(bytes: &[u8]) -> Result<BTreeSet<String>> {
    // Older generated catalogs may have machine metadata this build no longer supports.
    let catalog: PublishedAssets = serde_json::from_slice(bytes)?;
    Ok(catalog
        .machines
        .into_iter()
        .flat_map(|machine| {
            let mut paths = vec![
                machine.thumbnail_url,
                machine.viewer_url,
                machine.original_url,
            ];
            paths.extend(machine.exports.into_iter().map(|export| export.url));
            paths.extend(machine.designers.into_iter().filter_map(|designer| designer.avatar_url));
            paths
        })
        .chain(catalog.designers.into_iter().filter_map(|designer| designer.avatar_url))
        .collect())
}

/// Remove only previously advertised generated files, leaving unrelated output
/// files intact. A removal PR must not leave an old direct-download URL alive.
fn prune_generated_files(
    output: &Path,
    previous: &BTreeSet<String>,
    current: &BTreeSet<String>,
) -> Result<()> {
    let files = output.join("files");
    if !files.exists() {
        return Ok(());
    }
    let root = output.canonicalize()?;
    let files_root = files.canonicalize()?;
    ensure!(
        files_root == root.join("files"),
        "generated files directory escapes output"
    );
    for url in previous.difference(current) {
        let Some(relative) = url.strip_prefix("/files/") else {
            continue;
        };
        let relative = Path::new(relative);
        ensure!(
            relative
                .components()
                .all(|c| matches!(c, Component::Normal(_))),
            "unsafe generated asset path"
        );
        let candidate = files.join(relative);
        let actual = match candidate.canonicalize() {
            Ok(path) => path,
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => continue,
            Err(error) => return Err(error.into()),
        };
        ensure!(
            actual.starts_with(&files_root),
            "generated asset resolves outside output files"
        );
        std::fs::remove_file(&candidate)?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn removed_records_and_exports_disappear_without_deleting_unrelated_files() -> Result<()> {
        let temp = tempfile::tempdir()?;
        let root = temp.path();
        std::fs::create_dir_all(root.join("files/1/exports"))?;
        std::fs::write(root.join("files/1/exports/1.12.2.litematic"), b"old")?;
        std::fs::write(root.join("files/1/viewer.litematic"), b"keep")?;
        std::fs::write(root.join("unrelated.txt"), b"keep")?;
        let old = BTreeSet::from([
            "/files/1/exports/1.12.2.litematic".into(),
            "/files/1/viewer.litematic".into(),
        ]);
        let new = BTreeSet::from(["/files/1/viewer.litematic".into()]);
        prune_generated_files(root, &old, &new)?;
        assert!(!root.join("files/1/exports/1.12.2.litematic").exists());
        assert!(root.join("files/1/viewer.litematic").exists());
        assert!(root.join("unrelated.txt").exists());
        assert!(prune_generated_files(
            root,
            &BTreeSet::from(["/files/../unrelated.txt".into()]),
            &BTreeSet::new()
        )
        .is_err());
        assert!(root.join("unrelated.txt").exists());
        Ok(())
    }
}
