use crate::{
    archive::{pipeline_revision, Archive},
    engine::Engine,
    prepare::{prepare_machine, ArchivedOptimization, PreparationCache},
    sha256,
};
use anyhow::{anyhow, ensure, Context, Result};
use fmdb_core::{AssumedMcjeVersionSupport, Machine, MovementMode, VersionChecks, TRANSFORMATION_BITS};
use nucleation::formats::snapshot::{from_snapshot, to_snapshot};
use rayon::prelude::*;
use serde::{Deserialize, Serialize};
use std::{
    collections::{BTreeMap, BTreeSet},
    fs::File,
    io::{ErrorKind, Read},
    path::{Path, PathBuf},
};
use time::{format_description::well_known::Rfc3339, macros::format_description, OffsetDateTime};

pub use crate::prepare::Prepared;

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(untagged)]
pub enum DesignerInput {
    Username(String),
    Profile(DesignerProfile),
}

impl DesignerInput {
    pub(crate) fn profile(&self) -> DesignerProfile {
        match self {
            Self::Username(username) => DesignerProfile {
                dc_username: Some(username.clone()),
                ..DesignerProfile::default()
            },
            Self::Profile(profile) => profile.clone(),
        }
    }
}

#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
#[serde(deny_unknown_fields)]
pub struct DesignerProfile {
    #[serde(skip_serializing_if = "Option::is_none")]
    pub dc_username: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub dc_name: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub mc_name: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub youtube_name: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub youtube_username: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub dc_user_id: Option<String>,
}

impl DesignerProfile {
    pub(crate) fn validate(&self) -> Result<()> {
        let fields = [
            ("dc_username", &self.dc_username),
            ("dc_name", &self.dc_name),
            ("mc_name", &self.mc_name),
            ("youtube_name", &self.youtube_name),
            ("youtube_username", &self.youtube_username),
            ("dc_user_id", &self.dc_user_id),
        ];
        ensure!(
            fields.iter().any(|(_, value)| value.is_some()),
            "designer must specify at least one identity field"
        );
        for (field, value) in fields {
            if let Some(value) = value {
                ensure!(
                    !value.is_empty()
                        && value.trim() == value
                        && !value.chars().any(char::is_control)
                        && (field != "dc_username" || value.len() <= 64),
                    "invalid designer {field}"
                );
            }
        }
        if let Some(id) = &self.dc_user_id {
            ensure!(
                id.len() <= 20 && id.bytes().all(|digit| digit.is_ascii_digit()),
                "dc_user_id must contain only digits and be at most 20 characters"
            );
        }
        Ok(())
    }
}
#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
#[serde(deny_unknown_fields)]
pub struct Metadata {
    #[serde(default, alias = "authors")]
    pub designers: Vec<DesignerInput>,
    pub creation_date: Option<String>,
    pub source_url: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub description: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub simulation_engine: Option<String>,
    #[serde(
        default,
        deserialize_with = "crate::starting_sequence::deserialize_sequences",
        skip_serializing_if = "Vec::is_empty"
    )]
    pub starting_sequence: Vec<Vec<crate::starting_sequence::StartingStep>>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub optimize: Option<bool>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub manual_stats: Option<ManualStats>,
}

#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct ManualStats {
    pub assumed_mcje_version_support: AssumedMcjeVersionSupport,
    pub movement_modes: Vec<MovementMode>,
}

impl Metadata {
    pub(crate) fn optimization_enabled(&self) -> bool {
        self.optimize.unwrap_or(true)
    }

    pub(crate) fn selected_engine(&self) -> Result<Option<Engine>> {
        self.simulation_engine
            .as_deref()
            .map(str::parse)
            .transpose()
            .context("invalid simulation_engine")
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
        const MAX_DESCRIPTION_LENGTH: usize = 140;
        let selected_engine = self.selected_engine()?;
        if let Some(description) = &self.description {
            ensure!(
                description.chars().count() <= MAX_DESCRIPTION_LENGTH,
                "description must be at most {MAX_DESCRIPTION_LENGTH} characters"
            );
        }
        for steps in &self.starting_sequence {
            ensure!(
                !steps.is_empty(),
                "each starting_sequence entry must contain at least one step"
            );
            crate::starting_sequence::validate(steps)?;
        }
        if let Some(stats) = &self.manual_stats {
            ensure!(
                selected_engine.is_none(),
                "manual stats cannot specify a simulation engine"
            );
            ensure!(stats.assumed_mcje_version_support >= AssumedMcjeVersionSupport::BETA_1_5,
                "manual stats require a Java Edition release from Beta 1.5 onward");
            ensure!(!stats.movement_modes.is_empty(), "manual stats require a movement mode");
            ensure!(
                fmdb_core::movement_mode_count(&stats.movement_modes) == stats.movement_modes.len(),
                "manual stats contain duplicate movement modes"
            );
            for mode in &stats.movement_modes {
                ensure!([mode.x, mode.y, mode.z] != [0; 3], "movement vector must be nonzero");
                ensure!(mode.cycle_gt.as_u32() != Some(0), "cycle must be positive");
                ensure!(
                    mode.transformation_mask & 1 == 1
                        && mode.transformation_mask & !TRANSFORMATION_BITS == 0,
                    "transformation mask must include the identity and only use the 48 defined bits"
                );
                ensure!(
                    mode.pinhole_size != Some(0) && mode.minimal_push_limit != Some(0),
                    "known pinhole size and minimal push limit must be positive"
                );
            }
        }
        for designer in &self.designers {
            designer.profile().validate()?;
        }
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

fn read_limited(file: File, limit: u64, error: &str) -> Result<Vec<u8>> {
    let mut bytes = Vec::new();
    file.take(limit + 1).read_to_end(&mut bytes)?;
    ensure!(bytes.len() as u64 <= limit, "{error}");
    Ok(bytes)
}

fn read_schematic(path: &Path) -> Result<Vec<u8>> {
    read_limited(File::open(path)?, 16 * 1024 * 1024, "input exceeds 16 MiB")
}

fn source_path(path: &Path, root: &Path) -> String {
    path.strip_prefix(root)
        .unwrap_or(path)
        .to_string_lossy()
        .replace('\\', "/")
}

struct Sidecar {
    path: PathBuf,
    bytes: Option<Vec<u8>>,
}

impl Sidecar {
    fn read(schematic_path: &Path) -> Result<Self> {
        let path = schematic_path.with_extension("json");
        let bytes = match File::open(&path) {
            Ok(file) => Some(read_limited(file, 64 * 1024, "metadata exceeds 64 KiB")?),
            Err(error) if error.kind() == ErrorKind::NotFound => None,
            Err(error) => return Err(error).with_context(|| format!("open {}", path.display())),
        };
        Ok(Self { path, bytes })
    }

    fn sha256(&self) -> String {
        // An empty hash records that the sidecar was absent.
        self.bytes.as_deref().map(sha256).unwrap_or_default()
    }

    fn parse(&self) -> Result<Metadata> {
        let metadata = match &self.bytes {
            Some(bytes) => serde_json::from_slice(bytes)
                .with_context(|| format!("parse {}", self.path.display()))?,
            None => Metadata::default(),
        };
        metadata.validate()?;
        Ok(metadata)
    }
}

pub fn prepare(path: &Path, root: &Path, max_ticks: u32) -> Result<Prepared> {
    let original = read_schematic(path)?;
    let hash = sha256(&original);
    prepare_machine(
        path,
        source_path(path, root),
        original,
        hash,
        Sidecar::read(path)?.parse()?,
        max_ticks,
        PreparationCache::default(),
    )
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
    pub metadata_updated: usize,
    pub unchanged: usize,
    pub relocated: usize,
    pub failed: Vec<ImportFailure>,
    pub hashes: Vec<String>,
}
#[derive(Debug, Serialize)]
pub struct ImportFailure {
    pub path: String,
    pub error: String,
}

enum ImportOutcome {
    Imported { optimized: bool },
    MetadataUpdated,
    Unchanged,
}

/// Inputs are read with the database on the calling thread. Only preparation
/// crosses worker boundaries; database writes and source moves retain source order.
struct SourceWork {
    path: PathBuf,
    original: Vec<u8>,
    hash: String,
    metadata: Metadata,
    sidecar: Sidecar,
    cached: Option<crate::archive::ImportState>,
    current: bool,
    prepared: Option<Prepared>,
    publication: Option<crate::optimized_publication::Publication>,
    locked_checks: Vec<(bool, VersionChecks)>,
}

pub fn import_directory(
    archive: &mut Archive,
    directory: &Path,
    max_ticks: u32,
) -> Result<ImportReport> {
    Ok(run_directory(archive, directory, max_ticks, false)?.commit())
}

/// A sync keeps the source moves reversible until its staged database replaces
/// the real database. Dropping this value restores the original source paths.
pub struct PendingImport {
    pub report: ImportReport,
    moves: crate::organize::Moves,
}

impl PendingImport {
    pub fn commit(mut self) -> ImportReport {
        self.moves.commit();
        self.report
    }
}

pub fn stage_directory(
    archive: &mut Archive,
    directory: &Path,
    max_ticks: u32,
) -> Result<PendingImport> {
    run_directory(archive, directory, max_ticks, true)
}

fn run_directory(
    archive: &mut Archive,
    directory: &Path,
    max_ticks: u32,
    staged: bool,
) -> Result<PendingImport> {
    let mut report = ImportReport::default();
    let mut moves = crate::organize::Moves::default();
    let mut seen = BTreeSet::new();
    let revision = pipeline_revision();
    let root = directory
        .canonicalize()
        .context("resolve import directory")?;
    let directory = root.as_path();
    let paths = sources(directory)?;
    let mut sidecar_users = BTreeMap::<PathBuf, usize>::new();
    for path in &paths {
        if let Ok(sidecar) = path.with_extension("json").canonicalize() {
            *sidecar_users.entry(sidecar).or_default() += 1;
        }
    }
    // Bound the number of fully prepared machines retained in memory.
    for batch in paths.chunks(rayon::current_num_threads().max(1)) {
        let inputs: Vec<Result<_>> = batch
            .iter()
            .map(|path| {
                let original = read_schematic(path)?;
                let hash = sha256(&original);
                let sidecar = Sidecar::read(path)?;
                ensure!(
                    sidecar.bytes.is_none()
                        || sidecar_users.get(&sidecar.path.canonicalize()?) == Some(&1),
                    "metadata sidecar is shared by multiple source files: {}",
                    sidecar.path.display()
                );
                let metadata = sidecar.parse()?;
                let cached = archive.import_state(&hash)?;
                let current = cached.as_ref().is_some_and(|record| {
                    record.reimport_locked
                        || (record.pipeline_revision == revision
                            && record.metadata.manual_stats.is_none()
                            && metadata.manual_stats.is_none()
                            && record.metadata.starting_sequence == metadata.starting_sequence
                            && record.metadata.simulation_engine == metadata.simulation_engine
                            && record.metadata.optimization_enabled() == metadata.optimization_enabled()
                            && record.minimum_version.zip(record.version_checks.as_ref()).is_some_and(|(version, checks)| {
                                checks.max_ticks == max_ticks && crate::stats::checks_current(version, checks)
                            })
                            && record.max_ticks == max_ticks)
                });
                let existing_variant = if let Some(record) = cached.as_ref().filter(|record| {
                    current && metadata.optimization_enabled() && record.needs_optimized_publication
                }) {
                    let blobs = archive.blobs(record.id)?;
                    let machine = archive.machine(record.id)?;
                    Some((blobs, machine))
                } else {
                    None
                };
                let locked = cached.as_ref().filter(|record| record.reimport_locked).map(|record| {
                    Ok::<_, anyhow::Error>((
                        archive.blobs(record.id)?,
                        archive.version_checks(record.id, true)?,
                    ))
                }).transpose()?;
                // The v16 optimizer and pinned physics integrations are the same after this
                // migration. Reuse its search result if preparation confirms the exact source
                // snapshot, primary engine, movement proof and startup sequences.
                const V16_PIPELINE: &str = "119f73bcc03c181ee73c71a22d9fff9154ddcdfed1423b0b8d8abb6d65def86e";
                let previous = cached.as_ref().filter(|record| {
                    !current
                        && record.version_checks.is_none()
                        && record.pipeline_revision == V16_PIPELINE
                        && record.max_ticks == max_ticks
                        && record.metadata.starting_sequence == metadata.starting_sequence
                        && record.metadata.simulation_engine == metadata.simulation_engine
                        && record.metadata.optimization_enabled() == metadata.optimization_enabled()
                }).map(|record| -> Result<_> {
                    let blobs = archive.blobs(record.id)?;
                    let modes = archive.machine(record.id)?.movement_modes;
                    let publication = archive.optimized_publication(record.id)?;
                    Ok(blobs.optimization.map(|report| ArchivedOptimization {
                        original_ir: blobs.ir,
                        original_viewer: blobs.viewer,
                        original_thumbnail: blobs.isometric,
                        publication,
                        modes,
                        optimization: crate::optimization::Optimization { report, ir: blobs.optimized_ir },
                    }))
                }).transpose()?.flatten();
                Ok((SourceWork {
                    path: path.clone(),
                    original,
                    hash,
                    metadata,
                    sidecar,
                    cached,
                    current,
                    prepared: None,
                    publication: None,
                    locked_checks: Vec::new(),
                }, existing_variant, locked, previous))
            })
            .collect();
        let prepared: Vec<Result<SourceWork>> = inputs
            .into_par_iter()
            .map(|input| {
                let (mut work, existing_variant, locked, previous) = input?;
                if !work.current {
                    let reusable = work
                        .cached
                        .as_ref()
                        .filter(|record| {
                            record.pipeline_revision == revision
                                && record.max_ticks == max_ticks
                                && record.metadata.starting_sequence
                                    == work.metadata.starting_sequence
                                && record.metadata.simulation_engine
                                    == work.metadata.simulation_engine
                        })
                        .and_then(|record| record.version_checks.as_ref());
                    let prepared = prepare_machine(
                        work.cached
                            .as_ref()
                            .map(|record| Path::new(&record.original_filename))
                            .unwrap_or(&work.path),
                        source_path(&work.path, directory),
                        std::mem::take(&mut work.original),
                        work.hash.clone(),
                        work.metadata.clone(),
                        max_ticks,
                        PreparationCache { checks: reusable, archived_optimization: previous },
                    )?;
                    work.publication = crate::optimized_publication::render_prepared(&prepared, max_ticks)?;
                    work.prepared = Some(prepared);
                } else if let Some((blobs, machine)) = existing_variant {
                    let report = blobs.optimization.context("missing saved optimization report")?;
                    let variant = report.variant.context("missing saved optimized variant")?;
                    work.publication = Some(crate::optimized_publication::render(
                        blobs.optimized_ir.as_deref().context("missing saved optimized snapshot")?,
                        &variant,
                        report.simulation_engine.parse()?,
                        &machine.movement_modes,
                        blobs.max_ticks,
                    )?);
                }
                if let Some((blobs, optimized_cache)) = locked {
                    let record = work.cached.as_ref().unwrap();
                    work.locked_checks = check_locked_builds(
                        &blobs, record.minimum_version, &record.metadata,
                        record.version_checks.as_ref(), optimized_cache.as_ref(),
                        work.publication.is_none(),
                    )?;
                }
                Ok(work)
            })
            .collect();
        for (path, work) in batch.iter().zip(prepared) {
            archive
                .connection
                .execute_batch("SAVEPOINT import_machine")?;
            let mut file_moves = crate::organize::Moves::default();
            let result = (|| -> Result<(String, ImportOutcome, i64)> {
                let work = work?;
                let hash = work.hash;
                ensure!(
                    !seen.contains(&hash),
                    "duplicate source bytes in import directory"
                );
                let metadata_sha256 = work.sidecar.sha256();
                if let Some(existing) = work.cached.as_ref().filter(|_| work.current) {
                    ensure!(
                        existing.metadata.starting_sequence == work.metadata.starting_sequence,
                        "unlock machine #{} before changing its starting_sequence",
                        existing.id
                    );
                    ensure!(
                        existing.metadata.manual_stats == work.metadata.manual_stats,
                        "unlock machine #{} before changing its manual stats",
                        existing.id
                    );
                    ensure!(
                        existing.metadata.simulation_engine == work.metadata.simulation_engine,
                        "unlock machine #{} before changing its simulation engine",
                        existing.id
                    );
                    ensure!(
                        existing.metadata.optimization_enabled() == work.metadata.optimization_enabled(),
                        "unlock machine #{} before changing its optimize flag",
                        existing.id
                    );
                    let changed = archive.update_metadata(
                        existing.id,
                        &existing.source_path,
                        &work.metadata,
                        &metadata_sha256,
                    )?;
                    for (optimized, checks) in &work.locked_checks {
                        archive.put_version_checks(existing.id, *optimized, checks)?;
                    }
                    let outcome = if let Some(publication) = &work.publication {
                        archive.put_optimized_publication(existing.id, publication)?;
                        ImportOutcome::Imported { optimized: true }
                    } else if changed {
                        eprintln!("updated metadata #{}: {}", existing.id, path.display());
                        ImportOutcome::MetadataUpdated
                    } else {
                        ImportOutcome::Unchanged
                    };
                    return Ok((hash, outcome, existing.id));
                }

                let prepared = work.prepared.context("missing prepared machine")?;
                let thumbnail = match (&prepared.archived_thumbnail, work.cached) {
                    (Some(thumbnail), _) => Some(thumbnail.clone()),
                    (None, Some(record)) => archive.cached_thumbnail(record.id, &revision, &prepared.viewer)?,
                    (None, None) => None,
                };
                let thumbnail = match thumbnail {
                    Some(bytes) => bytes,
                    None => crate::site::render_thumbnail(&prepared.viewer, prepared.blocks.len())?,
                };
                let id = archive.put_imported(
                    &prepared,
                    &thumbnail,
                    max_ticks,
                    &revision,
                    Some(&metadata_sha256),
                    work.publication.as_ref(),
                )?;
                Ok((
                    hash,
                    ImportOutcome::Imported { optimized: work.publication.is_some() },
                    id,
                ))
            })()
            .and_then(|(hash, outcome, id)| {
                let machine = archive.machine(id)?;
                let destination = crate::organize::destination(directory, &machine)?;
                let relocated = file_moves.relocate(
                    directory,
                    &path,
                    &destination,
                    Sidecar::read(&path)?.bytes.is_some(),
                )?;
                let relative = source_path(&destination, directory);
                archive.connection.execute(
                    "UPDATE flying_machines SET source_path=?1 WHERE id=?2 AND source_path<>?1",
                    rusqlite::params![relative, id],
                )?;
                archive.connection.execute_batch("RELEASE import_machine")?;
                if relocated {
                    eprintln!(
                        "organized #{id}: {} -> {}",
                        path.display(),
                        destination.display()
                    );
                }
                if let ImportOutcome::Imported { optimized } = outcome {
                    eprintln!(
                        "imported #{id}: {} ({} blocks, {} movement modes, verified: {})",
                        destination.display(),
                        machine.block_count,
                        machine.movement_modes.len(),
                        crate::stats::summary(&machine.verified)
                    );
                    if optimized && machine.direction_count > 1 {
                        eprintln!(
                            "optimized #{id} has {} flight directions. Download the optimized export and test stopping and turning during flight in Minecraft.",
                            machine.direction_count
                        );
                    }
                }
                Ok((hash, outcome, relocated))
            });
            match result {
                Ok((hash, outcome, relocated)) => {
                    if staged {
                        moves.append(&mut file_moves);
                    } else {
                        file_moves.commit();
                    }
                    seen.insert(hash.clone());
                    report.relocated += usize::from(relocated);
                    match outcome {
                        ImportOutcome::Imported { .. } => report.imported += 1,
                        ImportOutcome::MetadataUpdated => report.metadata_updated += 1,
                        ImportOutcome::Unchanged => report.unchanged += 1,
                    }
                    report.hashes.push(hash);
                }
                Err(error) => {
                    archive
                        .connection
                        .execute_batch("ROLLBACK TO import_machine; RELEASE import_machine")
                        .context("roll back rejected machine")?;
                    file_moves.rollback()?;
                    eprintln!("rejected {}: {error:#}", path.display());
                    report.failed.push(ImportFailure {
                        path: path.display().to_string(),
                        error: format!("{error:#}"),
                    });
                }
            }
        }
    }
    Ok(PendingImport { report, moves })
}

fn check_locked_builds(
    blobs: &crate::archive::Blobs,
    original_minimum: Option<AssumedMcjeVersionSupport>,
    metadata: &Metadata,
    original_cache: Option<&VersionChecks>,
    optimized_cache: Option<&VersionChecks>,
    include_optimized: bool,
) -> Result<Vec<(bool, VersionChecks)>> {
    let mut refreshed = Vec::new();
    let report = blobs.optimization.as_ref();
    let mut check = |optimized, ir: &[u8], minimum: Option<AssumedMcjeVersionSupport>,
                     starts: &[Vec<crate::starting_sequence::StartingStep>], cache: Option<&VersionChecks>| -> Result<()> {
        let schematic = from_snapshot(ir).context("decode saved compatibility build")?;
        let blocks = crate::schematic::extract_archive(&schematic)?;
        let version = minimum.unwrap_or_else(|| crate::schematic::assumed_mcje_version_support(&blocks));
        if cache.is_some_and(|checks| checks.max_ticks == blobs.max_ticks && crate::stats::checks_current(version, checks)) {
            return Ok(());
        }
        let entities = crate::entities::extract(&schematic)?;
        refreshed.push((optimized, crate::stats::version_checks(version, &blocks, &entities,
            blobs.max_ticks, starts, cache)));
        Ok(())
    };
    check(false, &blobs.ir, original_minimum, &metadata.starting_sequence, original_cache)?;
    if include_optimized && metadata.optimization_enabled() {
        if let Some((ir, variant)) = blobs.optimized_ir.as_deref().zip(report.and_then(|r| r.variant.as_ref())) {
            check(true, ir, None, &variant.starting_sequence, optimized_cache)?;
        }
    }
    Ok(refreshed)
}

pub(crate) fn snapshots_match(stored: &[u8], prepared: &[u8]) -> Result<bool> {
    if stored == prepared {
        return Ok(true);
    }
    // Import puts all entities in the default region. Their NBT compounds
    // serialize in hash map order, so compare entities as data and check
    // the rest of the snapshot separately.
    let mut stored = from_snapshot(stored).context("decode stored intermediate snapshot")?;
    let mut prepared = from_snapshot(prepared).context("decode prepared intermediate snapshot")?;
    if stored.default_region.entities != prepared.default_region.entities {
        return Ok(false);
    }
    stored.default_region.entities.clear();
    prepared.default_region.entities.clear();
    Ok(to_snapshot(&stored)? == to_snapshot(&prepared)?)
}

pub fn verify(archive: &Archive, directory: &Path, render: bool) -> Result<()> {
    let catalog = archive.catalog()?;
    let mut matched = BTreeSet::new();
    let revision = pipeline_revision();
    for path in sources(directory)? {
        let bytes = read_schematic(&path)?;
        let hash = sha256(&bytes);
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
        ensure!(blobs.original == bytes, "original BLOB differs from source");
        let metadata = Sidecar::read(&path)?.parse()?;
        let relative = source_path(&path, directory);
        ensure!(
            blobs.source_path == relative,
            "source path changed; reimport {}",
            path.display()
        );
        ensure!(
            machine.creation_date == metadata.timestamp()?
                && machine.source_url == metadata.source_url,
            "source metadata mismatch"
        );
        let designers: Vec<_> = machine.designers.iter().map(|a| a.id).collect();
        ensure!(
            designers == archive.resolve_designer_ids(&metadata)?,
            "designer metadata mismatch"
        );
        ensure!(
            serde_json::from_str::<Metadata>(&blobs.metadata)? == metadata,
            "sidecar metadata mismatch"
        );
        crate::archive::validate_thumbnail(&blobs.isometric)?;
        if let Some(stats) = &metadata.manual_stats {
            ensure!(
                blobs.reimport_locked
                    && machine.movement_modes == stats.movement_modes
                    && machine.assumed_mcje_version_support == Some(stats.assumed_mcje_version_support),
                "stored manual movement or version support differs from the sidecar, or the record is unlocked"
            );
        }
        if blobs.reimport_locked {
            let original_checks = archive.version_checks(machine.id, false)?;
            let optimized_checks = archive.version_checks(machine.id, true)?;
            ensure!(check_locked_builds(
                &blobs, machine.assumed_mcje_version_support, &metadata,
                original_checks.as_ref(), optimized_checks.as_ref(), true,
            )?.is_empty(), "locked compatibility checks are stale for {}; run sync", machine.id);
            continue;
        }
        ensure!(
            blobs.pipeline_revision == revision,
            "generation pipeline changed; reimport {}",
            path.display()
        );
        ensure!(
            !crate::stats::stale(&machine.engine_results),
            "movement engines changed; reimport {}",
            path.display()
        );
        let prepared = prepare_machine(
            // The upload name is provenance, independent of the organized source path.
            Path::new(&machine.original_filename),
            relative,
            bytes,
            hash,
            metadata,
            blobs.max_ticks,
            PreparationCache::default(),
        )
        .with_context(|| format!("verify {}", path.display()))?;
        ensure!(
            machine.name == prepared.name
                && machine.original_filename == prepared.original_filename
                && machine.original_format == prepared.original_format,
            "filename/display metadata mismatch"
        );
        ensure!(
            machine.source_data_version == prepared.source_data_version,
            "source metadata mismatch"
        );
        ensure!(
            [machine.size_x, machine.size_y, machine.size_z] == prepared.dimensions
                && machine.block_count == crate::counts::block_count(&prepared.palette)
                && machine.entity_count == Some(crate::counts::entity_count(&prepared.schematic)),
            "size/count mismatch"
        );
        ensure!(
            machine.block_palette == prepared.palette && machine.movement_modes == prepared.modes,
            "computed statistics mismatch"
        );
        ensure!(
            machine.verified == prepared.verified
                && machine.engine_results == prepared.engine_results,
            "engine verification mismatch: stored {:?} {:?}, computed {:?} {:?}",
            machine.verified,
            machine.engine_results,
            prepared.verified,
            prepared.engine_results
        );
        ensure!(
            machine.assumed_mcje_version_support == Some(prepared.assumed_mcje_version_support),
            "assumed MCJE version support mismatch"
        );
        ensure!(
            snapshots_match(&blobs.ir, &prepared.ir)?,
            "intermediate snapshot mismatch for {}",
            path.display()
        );
        let optimization = prepared.optimization.as_ref();
        ensure!(
            blobs.optimization.as_ref() == optimization.map(|result| &result.report),
            "stored starting sequences or optimization statistics differ"
        );
        ensure!(archive.version_checks(machine.id, false)?.as_ref() == Some(&prepared.version_checks),
            "stored compatibility checks differ from regenerated data");
        let optimized_ir = optimization.and_then(|result| result.ir.as_deref());
        let optimized_matches = match (blobs.optimized_ir.as_deref(), optimized_ir) {
            (Some(stored), Some(prepared)) => snapshots_match(stored, prepared)?,
            (None, None) => true,
            _ => false,
        };
        ensure!(optimized_matches, "optimized intermediate snapshot mismatch");
        let publication = archive.optimized_publication(machine.id)?;
        if let (Some(ir), Some(report)) = (optimized_ir, optimization.map(|result| &result.report)) {
            let variant = report.variant.as_ref().context("missing optimized variant report")?;
            let publication = publication.context("missing optimized publication; run sync")?;
            let (stats, checks, viewer) = crate::optimized_publication::prepare(
                ir, variant, report.simulation_engine.parse()?, &prepared.modes, blobs.max_ticks,
            )?;
            ensure!(stats == publication.stats && checks == publication.checks && viewer == publication.viewer,
                "optimized publication differs from regenerated data");
            crate::archive::validate_thumbnail(&publication.isometric)?;
            if render {
                verify_thumbnail(&publication.isometric, &viewer, variant.block_count)
                    .context("verify optimized thumbnail")?;
            }
        } else {
            ensure!(publication.is_none(), "unexpected optimized publication");
        }
        ensure!(
            blobs.viewer == prepared.viewer,
            "viewer data mismatch for {}",
            path.display()
        );
        if render {
            verify_thumbnail(&blobs.isometric, &prepared.viewer, prepared.blocks.len())?;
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

fn verify_thumbnail(stored: &[u8], viewer: &[u8], block_count: usize) -> Result<()> {
    let regenerated = crate::site::render_thumbnail(viewer, block_count)?;
    let old = image::load_from_memory_with_format(stored, image::ImageFormat::WebP)?.to_rgba8();
    let new = image::load_from_memory_with_format(&regenerated, image::ImageFormat::WebP)?.to_rgba8();
    let difference = old.as_raw().iter().zip(new.as_raw())
        .map(|(&a, &b)| f64::from(a.abs_diff(b))).sum::<f64>() / old.as_raw().len() as f64;
    ensure!(difference <= 1.0, "thumbnail pixels differ from regenerated image (mean channel error {difference:.3})");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn snapshot_verification_compares_entity_data_independent_of_nbt_order() -> Result<()> {
        use nucleation::{Entity, NbtValue, UniversalSchematic};

        let mut schematic = UniversalSchematic::new("entity snapshot".into());
        let mut entity = Entity::new("minecraft:tnt".into(), (0.5, 1., 0.5));
        entity.nbt.insert("fuse".into(), NbtValue::Int(17));
        entity.nbt.insert("OnGround".into(), NbtValue::Byte(0));
        schematic.add_entity(entity);
        let original = to_snapshot(&schematic)?;
        let entity = &mut schematic.default_region.entities[0];
        entity.nbt = [
            ("OnGround".into(), NbtValue::Byte(0)),
            ("fuse".into(), NbtValue::Int(17)),
        ]
        .into();
        assert!(snapshots_match(&original, &to_snapshot(&schematic)?)?);

        schematic.default_region.entities[0]
            .nbt
            .insert("fuse".into(), NbtValue::Int(18));
        assert!(!snapshots_match(&original, &to_snapshot(&schematic)?)?);
        Ok(())
    }

    #[test]
    fn sidecar_formats_and_dates() {
        let a:Metadata=serde_json::from_str(r#"{"designers":[{"dc_username":"skyepk"},"skyepk"],"creation_date":"2022-04-24 04:17:00+03:00"}"#).unwrap();
        a.validate().unwrap();
        assert_eq!(a.designers[0].profile(), a.designers[1].profile());
        let b: Metadata =
            serde_json::from_str(r#"{"creation_date":"2022-04-24T01:17:00Z"}"#).unwrap();
        assert_eq!(a.timestamp().unwrap(), b.timestamp().unwrap());
        assert!(serde_json::from_str::<Metadata>(r#"{"designer":[]}"#).is_err());
        assert!(serde_json::from_str::<Metadata>(r#"{"name":"custom"}"#).is_err());
    }
}
