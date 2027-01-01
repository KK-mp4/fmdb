use anyhow::{bail, ensure, Context, Result};
use clap::{Parser, Subcommand};
use fmdb_native::{archive::Archive, export, import, site};
use std::{
    path::{Path, PathBuf},
    process::Command,
};

#[derive(Parser)]
#[command(
    name = "fmdb",
    version,
    about = "GitOps archive for Minecraft Java flying machines"
)]
struct Cli {
    #[arg(long, global = true, default_value = "data/fmdb.sqlite3")]
    db: PathBuf,
    /// Maximum CPU workers for preparation and simulation (defaults to all available logical CPUs).
    #[arg(long, global = true, default_value_t = std::thread::available_parallelism().unwrap_or(std::num::NonZeroUsize::MIN))]
    jobs: std::num::NonZeroUsize,
    #[command(subcommand)]
    command: Commands,
}
#[derive(Subcommand)]
enum Commands {
    /// Import and organize sources, reusing cached machine data.
    Import {
        directory: PathBuf,
        #[arg(long, default_value_t = 6000)]
        max_ticks: u32,
    },
    /// Match the database exactly to the source directory. A failure changes nothing.
    Sync {
        directory: PathBuf,
        #[arg(long, default_value_t = 6000)]
        max_ticks: u32,
    },
    /// Recompute all source-derived fields and check database integrity.
    Verify {
        #[arg(default_value = "catalog")]
        directory: PathBuf,
        #[arg(long)]
        skip_render: bool,
    },
    /// Analyze without database changes or thumbnail generation.
    Analyze {
        path: PathBuf,
        #[arg(long, default_value_t = 6000)]
        max_ticks: u32,
    },
    /// Export a normalized record, rejecting lossy or unverified conversions.
    Export {
        id: i64,
        /// Export the optimized variant and print its startup instructions.
        #[arg(long)]
        optimized: bool,
        #[arg(long)]
        mc_version: String,
        #[arg(long)]
        format: String,
        #[arg(long)]
        output: PathBuf,
    },
    /// Extract static data into the already-built website (or a development public directory).
    BuildSite {
        #[arg(long, default_value = "dist")]
        out: PathBuf,
    },
    /// Print the metadata catalog, optionally applying a GraphQL filter object.
    List {
        #[arg(long, default_value = "{}")]
        filter: String,
    },
    /// Regenerate stored display names from verified movement modes.
    RenameMachines,
    /// Prepare checksum-pinned official vanilla assets.
    Assets {
        #[command(subcommand)]
        command: AssetsCommand,
    },
    /// Fetch and validate upstream simulator changes before replacing the pinned copy.
    Simulator {
        #[command(subcommand)]
        command: SimulatorCommand,
    },
}
#[derive(Subcommand)]
enum AssetsCommand {
    Prepare,
}
#[derive(Subcommand)]
enum SimulatorCommand {
    Update {
        #[arg(long, default_value = "main")]
        r#ref: String,
    },
}

fn existing(path: &Path) -> Result<Archive> {
    ensure!(
        path.is_file(),
        "database does not exist: {}; import or sync first",
        path.display()
    );
    Archive::read_only(path)
}
fn report(report: &import::ImportReport) -> Result<()> {
    println!(
        "{} imported, {} metadata updated, {} unchanged, {} relocated, {} rejected",
        report.imported,
        report.metadata_updated,
        report.unchanged,
        report.relocated,
        report.failed.len()
    );
    ensure!(
        report.failed.is_empty(),
        "one or more machines failed; rejected machines were not stored"
    );
    Ok(())
}

fn sync(database: &Path, directory: &Path, max_ticks: u32) -> Result<()> {
    let parent = database
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    std::fs::create_dir_all(parent)?;
    let temp = tempfile::NamedTempFile::new_in(parent)?;
    if database.exists() {
        let current = existing(database)?;
        current
            .connection
            .backup(rusqlite::DatabaseName::Main, temp.path(), None)?;
    }
    let mut candidate = Archive::open(temp.path())?;
    let imported = import::stage_directory(&mut candidate, directory, max_ticks)?;
    report(&imported.report)?;
    candidate.prune_to(&imported.report.hashes)?;
    drop(candidate);
    temp.persist(database)
        .context("replace archive after successful sync")?;
    imported.commit();
    Ok(())
}

fn update_simulator(reference: &str) -> Result<()> {
    let root = fmdb_native::project_root().canonicalize()?;
    let parent = root.join("vendor/engines/xcom-1.12.2").canonicalize()?;
    ensure!(
        parent.starts_with(&root),
        "simulator directory escapes project root"
    );
    let incoming = tempfile::Builder::new()
        .prefix(".update-")
        .tempdir_in(&parent)?;
    let upstream = incoming.path().join("upstream");
    ensure!(
        Command::new("python")
            .arg(root.join("scripts/vendor_simulator.py"))
            .arg("--ref")
            .arg(reference)
            .arg("--output")
            .arg(&upstream)
            .status()?
            .success(),
        "upstream fetch failed"
    );
    ensure!(
        Command::new("cargo")
            .args(["test", "--workspace", "--locked"])
            .env("FMDB_SIMULATOR_SOURCE", &upstream)
            .current_dir(&root)
            .status()?
            .success(),
        "candidate simulator failed regression checks; pinned sources are unchanged"
    );
    let current = parent.join("upstream");
    let previous = incoming.path().join("previous");
    ensure!(
        current.canonicalize()?.starts_with(&parent)
            && incoming.path().canonicalize()?.starts_with(&parent),
        "unsafe simulator replacement path"
    );
    std::fs::rename(&current, &previous)?;
    if let Err(error) = std::fs::rename(&upstream, &current) {
        std::fs::rename(&previous, &current)?;
        return Err(error.into());
    }
    let lock = std::fs::read(incoming.path().join("upstream.lock.json"))?;
    if let Err(error) = fmdb_native::write_atomic(&parent.join("upstream.lock.json"), &lock) {
        std::fs::rename(&current, &upstream)?;
        std::fs::rename(&previous, &current)?;
        return Err(error);
    }
    println!("Simulator updated; review and commit sources and upstream.lock.json, then resync the archive.");
    Ok(())
}

fn run() -> Result<()> {
    let cli = Cli::parse();
    let pool = rayon::ThreadPoolBuilder::new()
        .num_threads(cli.jobs.get())
        .build()
        .context("create import worker pool")?;
    pool.install(|| run_command(cli))
}

fn run_command(cli: Cli) -> Result<()> {
    if matches!(
        &cli.command,
        Commands::Import { .. }
            | Commands::Sync { .. }
            | Commands::Analyze { .. }
            | Commands::Verify { .. }
    ) {
        eprintln!("using {} CPU workers", cli.jobs);
    }
    match cli.command {
        Commands::Import {
            directory,
            max_ticks,
        } => {
            let mut archive = Archive::open(&cli.db)?;
            report(&import::import_directory(
                &mut archive,
                &directory,
                max_ticks,
            )?)
        }
        Commands::Sync {
            directory,
            max_ticks,
        } => sync(&cli.db, &directory, max_ticks),
        Commands::Verify {
            directory,
            skip_render,
        } => import::verify(&existing(&cli.db)?, &directory, !skip_render),
        Commands::Analyze { path, max_ticks } => {
            let paths = if path.is_dir() {
                import::sources(&path)?
            } else {
                vec![path.clone()]
            };
            let root = if path.is_dir() {
                path.clone()
            } else {
                path.parent().unwrap_or(Path::new(".")).to_owned()
            };
            let mut failed = false;
            for file in paths {
                match import::prepare(&file, &root, max_ticks) {
                    Ok(p) => println!(
                        "{}",
                        serde_json::json!({
                            "path": file,
                            "accepted": true,
                            "block_count": fmdb_native::counts::block_count(&p.palette),
                            "entity_count": fmdb_native::counts::entity_count(&p.schematic),
                            "dimensions": p.dimensions,
                            "assumed_mcje_version_support": p.assumed_mcje_version_support,
                            "minimal_push_limit": fmdb_core::minimal_push_limit(&p.modes),
                            "direction_count": fmdb_core::direction_count(&p.modes),
                            "movement_mode_count": fmdb_core::movement_mode_count(&p.modes),
                            "movement_modes": p.modes,
                            "verified": p.verified,
                            "engine_results": p.engine_results,
                            "starting_sequences": p.starting_sequences,
                            "optimization": p.optimization.map(|result| result.report),
                        })
                    ),
                    Err(error) => {
                        failed = true;
                        println!(
                            "{}",
                            serde_json::json!({"path":file,"accepted":false,"error":format!("{error:#}")})
                        );
                    }
                }
            }
            if failed {
                bail!("one or more sources were rejected");
            }
            Ok(())
        }
        Commands::Export {
            id,
            optimized,
            mc_version,
            format,
            output,
        } => {
            let archive = existing(&cli.db)?;
            let blobs = archive.blobs(id)?;
            let (ir, details) = if optimized {
                let ir = blobs
                    .optimized_ir
                    .as_deref()
                    .context("no verified optimized variant for this machine")?;
                let report = blobs.optimization.context("missing optimization report")?;
                let variant = report
                    .variant
                    .context("missing optimized startup instructions")?;
                let details = serde_json::to_string_pretty(&serde_json::json!({
                    "simulation_engine": report.simulation_engine,
                    "variant": variant,
                }))?;
                (ir, Some(details))
            } else {
                (blobs.ir.as_slice(), None)
            };
            let source = nucleation::formats::snapshot::from_snapshot(ir)?;
            fmdb_native::write_atomic(
                &output,
                &export::verified_export(&source, &mc_version, &format)?,
            )?;
            println!(
                "Exported #{id} for Minecraft {mc_version} to {}",
                output.display()
            );
            if let Some(details) = details {
                println!("{details}");
            }
            Ok(())
        }
        Commands::BuildSite { out } => site::build(&existing(&cli.db)?, &out),
        Commands::List { filter } => {
            let filter = fmdb_core::MachineFilter::parse(&filter)?;
            let mut catalog = existing(&cli.db)?.catalog()?;
            catalog.machines.retain(|m| filter.matches(m));
            println!("{}", serde_json::to_string_pretty(&catalog)?);
            Ok(())
        }
        Commands::RenameMachines => {
            let mut archive = Archive::open(&cli.db)?;
            let machines = archive.catalog()?.machines;
            let tx = archive.connection.transaction()?;
            for machine in &machines {
                tx.execute(
                    "UPDATE flying_machines SET name=?1, metadata_json=json_remove(metadata_json, '$.name') WHERE id=?2",
                    rusqlite::params![fmdb_core::machine_name(&machine.movement_modes), machine.id],
                )?;
            }
            tx.commit()?;
            println!("Updated {} machine names", machines.len());
            Ok(())
        }
        Commands::Assets {
            command: AssetsCommand::Prepare,
        } => {
            ensure!(
                Command::new("node")
                    .arg(fmdb_native::project_root().join("scripts/assets.mjs"))
                    .current_dir(fmdb_native::project_root())
                    .status()?
                    .success(),
                "asset preparation failed"
            );
            Ok(())
        }
        Commands::Simulator {
            command: SimulatorCommand::Update { r#ref },
        } => update_simulator(&r#ref),
    }
}
fn main() {
    if let Err(error) = run() {
        eprintln!("error: {error:#}");
        std::process::exit(1);
    }
}
