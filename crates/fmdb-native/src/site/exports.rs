use crate::{
    export::{verified_export, TARGETS},
    sha256, write_atomic,
};
use anyhow::Result;
use fmdb_core::{AssumedMcjeVersionSupport, ExportCapability, Machine};
use nucleation::UniversalSchematic;
use rusqlite::{params, Connection, OptionalExtension};
use std::{fs, io::ErrorKind, path::Path};

pub(super) struct ExportCache {
    connection: Connection,
    revision: String,
}

impl ExportCache {
    pub(super) fn open(path: &Path) -> Result<Self> {
        let connection = Connection::open(path)?;
        connection.execute_batch(
            "CREATE TABLE IF NOT EXISTS exports (
                revision TEXT NOT NULL,
                snapshot_sha256 TEXT NOT NULL,
                filename TEXT NOT NULL,
                bytes BLOB,
                PRIMARY KEY (revision, snapshot_sha256, filename)
            ) WITHOUT ROWID",
        )?;
        let revision = sha256(
            &[
                include_bytes!("../export.rs").as_slice(),
                include_bytes!("../schematic.rs").as_slice(),
                include_bytes!("../entities.rs").as_slice(),
                include_bytes!("../limits.rs").as_slice(),
                include_bytes!("../../../fmdb-core/src/model.rs").as_slice(),
                include_bytes!("../../../fmdb-core/src/transform.rs").as_slice(),
                include_bytes!("../../../../Cargo.lock").as_slice(),
            ]
            .concat(),
        );
        Ok(Self {
            connection,
            revision,
        })
    }

    pub(super) fn publish(
        &mut self,
        machine: &Machine,
        snapshot: &[u8],
        schematic: &UniversalSchematic,
        output: &Path,
        url_directory: &str,
    ) -> Result<Vec<ExportCapability>> {
        let snapshot_sha256 = sha256(snapshot);
        let mut lookup = self.connection.prepare_cached(
            "SELECT bytes FROM exports WHERE revision=?1 AND snapshot_sha256=?2 AND filename=?3",
        )?;
        let mut capabilities = Vec::new();
        let mut new_results = Vec::new();
        for (version, data_version, format) in export_targets(machine.assumed_mcje_version_support)
        {
            let filename = format!("{version}.{format}");
            let cached = lookup
                .query_row(params![self.revision, snapshot_sha256, filename], |row| {
                    row.get::<_, Option<Vec<u8>>>(0)
                })
                .optional()?;
            let cache_miss = cached.is_none();
            // A cached NULL means this conversion was attempted and failed verification.
            let bytes =
                cached.unwrap_or_else(|| match verified_export(schematic, version, format) {
                    Ok(bytes) => Some(bytes),
                    Err(error) => {
                        eprintln!(
                            "export unavailable: {} {version}/{format}: {error:#}",
                            machine.name
                        );
                        None
                    }
                });
            if let Some(bytes) = &bytes {
                publish_file(&output.join(&filename), bytes)?;
                capabilities.push(ExportCapability {
                    mc_version: version.into(),
                    data_version,
                    format: format.into(),
                    url: format!("{url_directory}/{filename}"),
                });
            }
            if cache_miss {
                new_results.push((filename, bytes));
            }
        }
        drop(lookup);
        if !new_results.is_empty() {
            let transaction = self.connection.transaction()?;
            {
                let mut insert = transaction.prepare_cached(
                    "INSERT INTO exports (revision, snapshot_sha256, filename, bytes)
                     VALUES (?1, ?2, ?3, ?4) ON CONFLICT DO NOTHING",
                )?;
                for (filename, bytes) in new_results {
                    insert.execute(params![self.revision, snapshot_sha256, filename, bytes])?;
                }
            }
            transaction.commit()?;
        }
        Ok(capabilities)
    }
}

fn export_targets(
    support: Option<AssumedMcjeVersionSupport>,
) -> impl Iterator<Item = (&'static str, i32, &'static str)> {
    use AssumedMcjeVersionSupport::*;
    let minimum_data_version = match support {
        Some(V1_13) => 1519,
        Some(V1_15) => 2225,
        // These releases all predate the earliest available target (1.12.2).
        None | Some(Beta1_7 | V1_5 | V1_8 | V1_11 | V1_12) => 0,
    };
    TARGETS
        .iter()
        .copied()
        .filter(move |&(_, data_version)| data_version >= minimum_data_version)
        .flat_map(|(version, data_version)| {
            ["litematic", "schem"]
                .into_iter()
                .filter(move |&format| format != "schem" || data_version >= 1631)
                .map(move |format| (version, data_version, format))
        })
}

pub(super) fn publish_file(path: &Path, bytes: &[u8]) -> Result<()> {
    match fs::read(path) {
        Ok(existing) if existing == bytes => return Ok(()),
        Ok(_) => {}
        Err(error) if error.kind() == ErrorKind::NotFound => {}
        Err(error) => return Err(error.into()),
    }
    write_atomic(path, bytes)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn exports_respect_the_assumed_minimum_version() {
        use AssumedMcjeVersionSupport::*;
        for (support, first_version) in [
            (None, "1.12.2"),
            (Some(Beta1_7), "1.12.2"),
            (Some(V1_5), "1.12.2"),
            (Some(V1_8), "1.12.2"),
            (Some(V1_11), "1.12.2"),
            (Some(V1_12), "1.12.2"),
            (Some(V1_13), "1.13.2"),
            (Some(V1_15), "1.15.2"),
        ] {
            let targets = export_targets(support).collect::<Vec<_>>();
            assert_eq!(targets[0].0, first_version);
            assert_eq!(targets.last().unwrap().0, "1.21.4");
            assert!(!targets.contains(&("1.12.2", 1343, "schem")));
        }
    }
}
