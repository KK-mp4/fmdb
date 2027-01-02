use crate::{
    counts,
    import::{DesignerProfile, Metadata, Prepared},
    optimized_publication::Publication,
    stats,
};
use anyhow::{ensure, Context, Result};
use fmdb_core::{Catalog, Designer, Machine};
use nucleation::formats::snapshot::from_snapshot;
use rusqlite::{params, Connection, OptionalExtension, TransactionBehavior};
use std::{collections::BTreeMap, path::Path};

const SCHEMA_VERSION: i32 = 20;

pub struct Archive {
    pub connection: Connection,
    schema_version: i32,
}
pub struct Blobs {
    pub original: Vec<u8>,
    pub ir: Vec<u8>,
    pub isometric: Vec<u8>,
    pub viewer: Vec<u8>,
    pub metadata: String,
    pub source_path: String,
    pub pipeline_revision: String,
    pub max_ticks: u32,
    pub reimport_locked: bool,
    pub optimization: Option<crate::optimization::Report>,
    pub optimized_ir: Option<Vec<u8>>,
}

pub(crate) struct ImportState {
    pub id: i64,
    pub original_filename: String,
    pub source_path: String,
    pub pipeline_revision: String,
    /// What each engine measured when the machine was last imported (empty before schema 9).
    pub engine_results: BTreeMap<String, fmdb_core::EngineResult>,
    pub max_ticks: u32,
    pub metadata: crate::import::Metadata,
    pub reimport_locked: bool,
    pub needs_optimized_publication: bool,
}

#[derive(serde::Serialize)]
pub struct OpenProblem {
    pub id: i64,
    pub solved: bool,
    pub difficulty: u8,
}

#[derive(serde::Serialize)]
pub struct TimelineEvent {
    pub title: String,
    pub occurred_at: i64,
    pub date_precision: String,
    pub description: Option<String>,
    pub source_url: Option<String>,
}

pub fn pipeline_revision() -> String {
    let mut content = Vec::new();
    for bytes in [
        include_bytes!("schematic.rs").as_slice(),
        include_bytes!("simulation.rs").as_slice(),
        include_bytes!("starting_sequence.rs").as_slice(),
        include_bytes!("engine/xcom.rs").as_slice(),
        include_bytes!("export.rs").as_slice(),
        include_bytes!("../../fmdb-core/src/transform.rs").as_slice(),
        include_bytes!("../../fmdb-core/src/model.rs").as_slice(),
        include_bytes!("prepare.rs").as_slice(),
        include_bytes!("optimization.rs").as_slice(),
        include_bytes!("optimized_publication.rs").as_slice(),
        include_bytes!("build_cost.rs").as_slice(),
        include_bytes!("entities.rs").as_slice(),
        include_bytes!("engine/mod.rs").as_slice(),
        include_bytes!("../../../Cargo.lock").as_slice(),
        include_bytes!("../../../pnpm-lock.yaml").as_slice(),
        include_bytes!("../../../package.json").as_slice(),
        include_bytes!("../../../vendor/engines/xcom-1.12.2/adapter/adapter.cpp").as_slice(),
        include_bytes!("../../../vendor/engines/xcom-1.12.2/adapter/adapter.h").as_slice(),
        include_bytes!("../../../vendor/engines/xcom-1.12.2/adapter/hooks.patch").as_slice(),
        include_bytes!("../../../vendor/engines/xcom-1.12.2/adapter/piston-move.patch").as_slice(),
        include_bytes!("../../../web/renderer.ts").as_slice(),
        include_bytes!("../../../web/render.ts").as_slice(),
        include_bytes!("../../../web/render.html").as_slice(),
        include_bytes!("../../../scripts/render.mjs").as_slice(),
        include_bytes!("../../../vendor/engines/xcom-1.12.2/upstream.lock.json").as_slice(),
    ] {
        content.extend_from_slice(bytes);
    }
    // The selected Dryhb engine can supply admission, modes and transformation masks.
    for engine in [
        crate::engine::Engine::Mc18CoreTnt,
        crate::engine::Engine::Mc112CoreTnt,
        crate::engine::Engine::Mc263CoreTnt,
    ] {
        content.extend_from_slice(engine.revision().as_bytes());
    }
    content.extend_from_slice(
        b"fmdb-schema2/nucleation0.14.1/renderer1.6.1/chromium-playwright1.57/isometric640x480-v2",
    );
    if let Ok(lock) = std::fs::read(crate::project_root().join("assets.lock.json")) {
        content.extend(lock);
    }
    let revision = crate::sha256(&content);
    // These hashes differ only in equivalent preparation code or designer metadata.
    if matches!(
        revision.as_str(),
        "233dff670765c7c33a0683d4bcb06a09d9d001b64b9efcb2456f3cafd169a6fc"
            | "a508e45abc251350430187c2878c715a4988d5e9cc3b1ab6ca7523c5e6dc220a"
            | "298b197294d79b9fd6f520ec49249a634fef7eabf5a480151423829f52895d6c"
    ) {
        return "3a9edd17bdac16045ec78b88868e3bee5a5bbb9409a962ae96271cd0c062f2f4".into();
    }
    // Only added verification fields to model.rs and prepare.rs (engine results carry their own engine revisions);
    // nothing simulated or rendered changed, so thumbnails stay valid.
    if matches!(
        revision.as_str(),
        "e72c45989e70cc59b997fa5cc252989b0cb998662ecacd72cbcdb623e17bc8ec"
            | "cf2d6fc481851f8622e01315cfcbca3576db9a7f08bdf6c893398763fd71d71b"
            | "345c1dbc5a9e7ac34ee7e32348f68d6dd95c341eed1f619b4c6fdbc97ee7d568"
    ) {
        return "49d5d5fdf0d940c61ccc8c52da8330f18425fc0372fd87e165c98b2562f567c6".into();
    }
    // Existing unlocked machines still take the same simulation and rendering paths.
    if revision == "517837a2b0bbc6e76e33408a95b9a0a3c6d344aeb41e43422bbb459eaaca08d4" {
        return "2beb5c3652c392e04c2ed71fae846fab0141fd9d4df139da540c73bf7de49fc4".into();
    }
    // Rotated trials that time out now leave their mode unconfirmed. They previously
    // rejected the import, so existing imports still have the same verified masks.
    if revision == "0f09eebf17e79e6854aca3ee397fb73989c2ace1689ac512f5e4e4b90fc852fb" {
        return "242ba5242bef4d80bf2c0da14c323d44de6b032c0f24521295c6a2546f2c8bce".into();
    }
    // The 1.8.9 fallback only runs for machines that previously failed admission.
    // Setting an explicit engine invalidates the import through the sidecar metadata.
    if matches!(
        revision.as_str(),
        "1b98b30b28c9c1d31e2f2810f1fe71c572360c687401b91299cea1fea6a1dcf7"
            | "9d58eaf4c53e4a5dd449c42d49ad3f650d2e2fc3478b4122b3b509db32f8b020"
    ) {
        return "f9f8b5397c5d6954a0eeb386cd8612bb3d6e9e4d3229492ab5f9d235cf2554fc".into();
    }
    // Existing builds and optimizer results remain valid. Import checks the
    // sidecar's optimize flag and generates missing publication assets separately.
    if revision == "b64721164d3171e2f8f5b415b36e4359a31efae35a058b862c28f3f38423d00c" {
        return "f2540621732707c13edce149b79b1a99436cbda2a5b89bcb9ba9c01ff2ca19de".into();
    }
    // Entity counts are projected from existing snapshots in the catalog.
    if revision == "f18c42a9eae5599789cfa96821fb16732bb020dff6683fa7a397edb2bf413096" {
        return "119f73bcc03c181ee73c71a22d9fff9154ddcdfed1423b0b8d8abb6d65def86e".into();
    }
    // No unlocked catalog source contains glass panes. The subsequent addition
    // of Designer.display_name only changes catalog metadata.
    if matches!(
        revision.as_str(),
        "9c16e1891f52271eb41415d8f15bf60d6ea0ff5c9acadb4277b6887549d3f2d3"
            | "e951584698de4043a2f4d4a6a208db7c39972a8b4d18020aadc9ea290e129738"
    ) {
        return "dfeb84bb67dc513b2efc6e93742d386bfdcdc90a25785c730649071010e0a2c4".into();
    }
    // The Beta 1.7.3 and 1.5 engines only add cross-checks: admission, modes and rendering are unchanged.
    if revision == "06254d3f649d0d9309c7e147e265cf4659432c9a8c43a3bda48b0ed778b54790" {
        return "dfeb84bb67dc513b2efc6e93742d386bfdcdc90a25785c730649071010e0a2c4".into();
    }
    revision
}

pub(crate) fn compatible_engine_revision(revision: String) -> String {
    // Engine measurements still use u32 tick counts. These revisions only
    // change how the same durations are read from catalog movement modes.
    match revision.as_str() {
        "accf4115337ccdff716363f0bd8b9895768a6dde60148232a4ec8e4170d1db33" =>
            "98134ed1ef322602b53c49703ef75dcc84f37a47add924528157e94f6bf80055".into(),
        "3a803d59c10e05a40c0f4bfe098f5f26c828a4ba0032378f251376ae5858725f" =>
            "3cdd6a4d919724666b8680babaf643c9c4ba487c02cb7fe3f28906b41bcbffdd".into(),
        "f8acadd0cbe302b4df03b688d25044661187614345cee4206a42c53e9b427155" =>
            "e8a73500bb592ae25b96a6786ec0c1c28e094042619a8f231c8ae94827c708c7".into(),
        "bbc6bcdd3806d4762858ce09301f59b068afec035783d3245f71f08db9bea222" =>
            "51a8b321a5fdbdcb708a81c44c9a8f7cd70aa65e636dde28646bae5cccdda6b2".into(),
        // Cobblestone and orange glazed terracotta use the same Dryhb states
        // as the previous palette, including the glazed terracotta facing.
        "1f98fba16a4920762950cc55b9a7e912106d980d751aed0335c0241be119b424" => {
            "07c3fe9f2a34d4ca5dbb441ae0f5e8db16bc7aff20ad97ea9f95936e2dc3967a".into()
        }
        "6f5d9a3e6ca8b2d566a860677019dec3dddd007c7464c8953ca578dc38e0897f" => {
            "6180cb9e2c2938065c925992998fb8153cf624716ff0e1a396e2ab2c57a1f8dd".into()
        }
        "a9a568437d9a2e5b2ffd1342a1c023fba6887aac00cab1d9c1a2185a61b0261c" => {
            "615735d153b9c705d7278393c7e3cc6d728a24ae2ed413b34ceef03cb6c03280".into()
        }
        "ccb12d1d25d95bf435bcc7ffd046e19bc99b1b4643c2a45a37c1a49c50eb213e" => {
            "c19de40132cc3cd9ffb5c5733420e30388859b9a4bd65f743f689ac57ccf0ca2".into()
        }
        // Only the material check for wall connections changed. The existing
        // catalog's sole wall machine (FM-1789) retains its modes and startup.
        "e30cd22e9e469b58fe624d550530b4deda781518abcc47a850c3c78a79c75608" => {
            "5bff1fa4e521a20895443c604938c93c2c1deaab744e7aca2cd4e8018482f74b".into()
        }
        "56ff7a4b0930ea061e306051bdcef3969742a7f470e75a8c8df7d8311a6da32a" => {
            "32366f618d330bbe92be3cf2615af38f6e1b639df988857505dca976c463200f".into()
        }
        "e37326a0942ae1ec09c7bdb7de0fdb49776e925d221c904874c52dc29a03e0b3" => {
            "f557eda2da6450d9e5bf8f5028dddb1020e3bb4b6b361b02c71148b89e3b6e02".into()
        }
        "5832489e7f30fa5a2ca639cf7a3d828ab65acb00c2f7696896b6a2ac908c323c" => {
            "3506083a4f7d460df11428cb810066b5aed2f150ffa5e36eebe2b5c2792e523f".into()
        }
        // Glass panes now select wall-capable engines. The simulators still
        // measure the same normalized wall states.
        "7ca0a91df57e5e3f310113a7f4e85794661c05a916bf4969446bd48266c4c5be" => {
            "5bff1fa4e521a20895443c604938c93c2c1deaab744e7aca2cd4e8018482f74b".into()
        }
        "1c856a132bdaf367b848f34f746ac14c641807d0ab13c53b4cbf98a53b39851f" => {
            "32366f618d330bbe92be3cf2615af38f6e1b639df988857505dca976c463200f".into()
        }
        "f45c97bb73d8e17d36261bc91d487c2bbbb03b4d7a2c753b61037521e19ea638" => {
            "f557eda2da6450d9e5bf8f5028dddb1020e3bb4b6b361b02c71148b89e3b6e02".into()
        }
        "c01e45533653f392f0e60dbf6b7ae44b1dd3dcb975e72733d8581c2e09da32e6" => {
            "3506083a4f7d460df11428cb810066b5aed2f150ffa5e36eebe2b5c2792e523f".into()
        }
        // Adding the Beta 1.7.3 and 1.5 engines touched the shared registry and build script; these engines
        // compile and run as before.
        "1a1fd618df5dc469a7106aeed65c936ab07f574c6a9333195ffb3102d6c84364" => {
            "5bff1fa4e521a20895443c604938c93c2c1deaab744e7aca2cd4e8018482f74b".into()
        }
        "7aa3fbccc56bd4926075fd6fc83997d9742ff543471e64a22e0b41850b19015d" => {
            "32366f618d330bbe92be3cf2615af38f6e1b639df988857505dca976c463200f".into()
        }
        "ca3c568077a47abfee901f0ceca63eeb20709f6d52fe0dc4ca354b3bf25ca703" => {
            "f557eda2da6450d9e5bf8f5028dddb1020e3bb4b6b361b02c71148b89e3b6e02".into()
        }
        "bbeed17667f0ef4010e32b3da2080ea20943de5d7022093144e432c6daef0adb" => {
            "3506083a4f7d460df11428cb810066b5aed2f150ffa5e36eebe2b5c2792e523f".into()
        }
        _ => revision,
    }
}

impl Archive {
    pub fn open(path: &Path) -> Result<Self> {
        if let Some(parent) = path.parent().filter(|p| !p.as_os_str().is_empty()) {
            std::fs::create_dir_all(parent)?;
        }
        let connection = Connection::open(path)?;
        Self::initialize(connection)
    }
    pub fn memory() -> Result<Self> {
        Self::initialize(Connection::open_in_memory()?)
    }
    pub fn read_only(path: &Path) -> Result<Self> {
        let connection =
            Connection::open_with_flags(path, rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY)?;
        let version: i32 = connection.query_row("PRAGMA user_version", [], |r| r.get(0))?;
        ensure!(
            (1..=SCHEMA_VERSION).contains(&version),
            "unsupported database schema {version}"
        );
        Ok(Self {
            connection,
            schema_version: version,
        })
    }
    fn initialize(mut connection: Connection) -> Result<Self> {
        connection.busy_timeout(std::time::Duration::from_secs(5))?;
        connection.pragma_update(None, "foreign_keys", "ON")?;
        let tx = connection.transaction_with_behavior(TransactionBehavior::Immediate)?;
        let version: i32 = tx.query_row("PRAGMA user_version", [], |r| r.get(0))?;
        ensure!(
            version <= SCHEMA_VERSION,
            "database schema is newer than this fmdb build"
        );
        if version == 0 {
            tx.execute_batch(include_str!("../../../migrations/001_archive.sql"))?;
        }
        if version < 2 {
            tx.execute_batch(include_str!(
                "../../../migrations/002_assumed_mcje_version_support.sql"
            ))?;
        }
        if version < 3 {
            tx.execute_batch(include_str!("../../../migrations/003_timeline_events.sql"))?;
        }
        if version < 4 {
            tx.execute_batch(include_str!("../../../migrations/004_metadata_sha256.sql"))?;
        }
        if version < 5 {
            tx.execute_batch(include_str!("../../../migrations/005_author_profiles.sql"))?;
        }
        if version < 6 {
            tx.execute_batch(include_str!("../../../migrations/006_designers.sql"))?;
        }
        if version < 7 {
            tx.execute_batch(include_str!(
                "../../../migrations/007_verified_movement.sql"
            ))?;
        }
        if version < 8 {
            tx.execute_batch(include_str!("../../../migrations/008_verified_stats.sql"))?;
        }
        if version < 9 {
            tx.execute_batch(include_str!("../../../migrations/009_engine_results.sql"))?;
        }
        if version < 10 {
            tx.execute_batch(include_str!("../../../migrations/010_engine_revisions.sql"))?;
        }
        if version < 11 {
            tx.execute_batch(include_str!("../../../migrations/011_open_problems.sql"))?;
        }
        if version < 12 {
            tx.execute_batch(include_str!("../../../migrations/012_reimport_lock.sql"))?;
        }
        if version == 13 {
            tx.execute_batch(include_str!("../../../migrations/014_restore_version_support.sql"))?;
        }
        if version < 15 {
            tx.execute_batch(include_str!("../../../migrations/015_machine_optimization.sql"))?;
        }
        if version < 16 {
            tx.execute_batch(include_str!("../../../migrations/016_optimized_publication.sql"))?;
        }
        if version < 17 {
            tx.execute_batch(include_str!("../../../migrations/017_designer_display_name.sql"))?;
        }
        if version < 18 {
            tx.execute_batch(include_str!("../../../migrations/018_open_problem_updates.sql"))?;
        }
        if version < 19 {
            tx.execute_batch(include_str!("../../../migrations/019_open_problem_updates.sql"))?;
        }
        if version < 20 {
            tx.execute_batch(include_str!("../../../migrations/020_open_problem_updates.sql"))?;
        }
        if version < SCHEMA_VERSION {
            tx.execute("UPDATE archive_meta SET value = ?1 WHERE key = 'schema_version'", [SCHEMA_VERSION.to_string()])?;
            tx.pragma_update(None, "user_version", SCHEMA_VERSION)?;
        }
        tx.commit()?;
        Ok(Self {
            connection,
            schema_version: SCHEMA_VERSION,
        })
    }
    pub fn by_hash(&self, hash: &str) -> Result<Option<i64>> {
        Ok(self
            .connection
            .query_row(
                "SELECT id FROM flying_machines WHERE original_sha256=?1",
                [hash],
                |r| r.get(0),
            )
            .optional()?)
    }

    pub(crate) fn import_state(&self, hash: &str) -> Result<Option<ImportState>> {
        Ok(self
            .connection
            .query_row(
                "SELECT id, source_path, pipeline_revision, COALESCE(engine_results, '{}'), max_ticks, original_filename, metadata_json, reimport_locked,
                        optimized_ir IS NOT NULL AND NOT EXISTS (SELECT 1 FROM optimized_publication WHERE machine_id=flying_machines.id)
                 FROM flying_machines WHERE original_sha256=?1",
                [hash],
                |row| {
                    Ok(ImportState {
                        id: row.get(0)?,
                        original_filename: row.get(5)?,
                        source_path: row.get(1)?,
                        pipeline_revision: row.get(2)?,
                        engine_results: serde_json::from_str(&row.get::<_, String>(3)?).unwrap_or_default(),
                        max_ticks: row.get(4)?,
                        metadata: serde_json::from_str(&row.get::<_, String>(6)?).map_err(|error| rusqlite::Error::FromSqlConversionFailure(6, rusqlite::types::Type::Text, Box::new(error)))?,
                        reimport_locked: row.get(7)?,
                        needs_optimized_publication: row.get(8)?,
                    })
                },
            )
            .optional()?)
    }

    pub(crate) fn cached_thumbnail(
        &self,
        id: i64,
        revision: &str,
        viewer: &[u8],
    ) -> Result<Option<Vec<u8>>> {
        Ok(self
            .connection
            .query_row(
                "SELECT isometric FROM flying_machines
                 WHERE id=?1 AND pipeline_revision=?2 AND viewer=?3",
                params![id, revision, viewer],
                |row| row.get(0),
            )
            .optional()?)
    }

    pub(crate) fn update_metadata(
        &mut self,
        id: i64,
        source_path: &str,
        metadata: &Metadata,
        hash: &str,
    ) -> Result<bool> {
        let tx = self.connection.savepoint()?;
        let (previous_metadata, previous_designers, previous_hash): (
            String,
            String,
            Option<String>,
        ) = tx.query_row(
            "SELECT metadata_json, json(designers), metadata_sha256
             FROM flying_machines WHERE id=?1 AND source_path=?2",
            params![id, source_path],
            |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)),
        )?;
        let metadata_json = serde_json::to_string(metadata)?;
        let designers_json = store_designer_ids(&tx, metadata)?;
        let changed = previous_metadata != metadata_json || previous_designers != designers_json;
        if changed {
            tx.execute(
                "UPDATE flying_machines
                 SET designers=jsonb(?1), creation_date=?2, source_url=?3,
                     metadata_json=?4, metadata_sha256=?5
                 WHERE id=?6",
                params![
                    designers_json,
                    metadata.timestamp()?,
                    metadata.source_url,
                    metadata_json,
                    hash,
                    id,
                ],
            )?;
        } else if previous_hash.as_deref() != Some(hash) {
            tx.execute(
                "UPDATE flying_machines SET metadata_sha256=?1 WHERE id=?2",
                params![hash, id],
            )?;
        }
        tx.commit()?;
        Ok(changed)
    }

    pub fn put(&mut self, p: &Prepared, webp: &[u8], max_ticks: u32) -> Result<i64> {
        let publication = crate::optimized_publication::render_prepared(p, max_ticks)?;
        self.put_imported(p, webp, max_ticks, &pipeline_revision(), None, publication.as_ref())
    }

    pub(crate) fn put_imported(
        &mut self,
        p: &Prepared,
        webp: &[u8],
        max_ticks: u32,
        revision: &str,
        metadata_sha256: Option<&str>,
        publication: Option<&Publication>,
    ) -> Result<i64> {
        validate_thumbnail(webp)?;
        ensure!(
            !p.modes.is_empty(),
            "cannot store a machine without movement modes"
        );
        let optimization_json = p
            .optimization
            .as_ref()
            .map(|optimization| serde_json::to_string(&optimization.report))
            .transpose()?;
        let optimized_ir = p
            .optimization
            .as_ref()
            .and_then(|optimization| optimization.ir.as_deref());
        ensure!(optimized_ir.is_some() == publication.is_some(), "optimized publication and snapshot must be stored together");
        let tx = self.connection.savepoint()?;
        let changed = tx.execute("INSERT INTO flying_machines(name,original_filename,original_format,original_sha256,source_path,source_data_version,
            original_file,ir,isometric,viewer,designers,creation_date,source_url,block_palette,movement_modes,size_x,size_y,size_z,
            block_count,metadata_json,pipeline_revision,max_ticks,assumed_mcje_version_support,metadata_sha256,
            verified,engine_results,reimport_locked,optimization_json,optimized_ir)
            VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,jsonb(?11),?12,?13,jsonb(?14),jsonb(?15),?16,?17,?18,?19,?20,?21,?22,?23,?24,?25,?26,?27,?28,?29)
            ON CONFLICT(original_sha256) DO UPDATE SET name=excluded.name,original_filename=excluded.original_filename,
            original_format=excluded.original_format,source_path=excluded.source_path,source_data_version=excluded.source_data_version,
            original_file=excluded.original_file,ir=excluded.ir,isometric=excluded.isometric,viewer=excluded.viewer,designers=excluded.designers,
            creation_date=excluded.creation_date,source_url=excluded.source_url,block_palette=excluded.block_palette,
            movement_modes=excluded.movement_modes,size_x=excluded.size_x,size_y=excluded.size_y,size_z=excluded.size_z,
            block_count=excluded.block_count,metadata_json=excluded.metadata_json,pipeline_revision=excluded.pipeline_revision,max_ticks=excluded.max_ticks,
            assumed_mcje_version_support=excluded.assumed_mcje_version_support,metadata_sha256=excluded.metadata_sha256,
            verified=excluded.verified,engine_results=excluded.engine_results,reimport_locked=excluded.reimport_locked,
            optimization_json=excluded.optimization_json,optimized_ir=excluded.optimized_ir
            WHERE flying_machines.reimport_locked=0",
            params![p.name,p.original_filename,p.original_format,p.original_sha256,p.source_path,p.source_data_version,p.original,p.ir,webp,p.viewer,
                store_designer_ids(&tx, &p.metadata)?,p.metadata.timestamp()?,p.metadata.source_url,serde_json::to_string(&p.palette)?,
                serde_json::to_string(&p.modes)?,p.dimensions[0],p.dimensions[1],p.dimensions[2],p.blocks.len() as u32,
                serde_json::to_string(&p.metadata)?,revision,max_ticks,p.assumed_mcje_version_support.as_str(),metadata_sha256,
                serde_json::to_string(&p.verified)?,serde_json::to_string(&p.engine_results)?,p.metadata.manual_stats.is_some(),optimization_json,optimized_ir])?;
        ensure!(changed == 1, "machine is locked against reimport");
        let id = tx.query_row(
            "SELECT id FROM flying_machines WHERE original_sha256=?1",
            [&p.original_sha256],
            |r| r.get(0),
        )?;
        match publication {
            Some(publication) => store_optimized_publication(&tx, id, publication)?,
            None => { tx.execute("DELETE FROM optimized_publication WHERE machine_id=?1", [id])?; }
        }
        tx.commit()?;
        Ok(id)
    }

    pub(crate) fn put_optimized_publication(&self, id: i64, publication: &Publication) -> Result<()> {
        store_optimized_publication(&self.connection, id, publication)
    }

    pub(crate) fn optimized_publication(&self, id: i64) -> Result<Option<Publication>> {
        if self.schema_version < 16 {
            return Ok(None);
        }
        let row = self.connection.query_row(
            "SELECT stats_json, viewer, isometric FROM optimized_publication WHERE machine_id=?1",
            [id],
            |r| Ok((r.get::<_, String>(0)?, r.get(1)?, r.get(2)?)),
        ).optional()?;
        row.map(|(stats, viewer, isometric)| Ok(Publication {
            stats: serde_json::from_str(&stats)?, viewer, isometric,
        })).transpose()
    }

    pub fn catalog(&self) -> Result<Catalog> {
        self.catalog_for(None)
    }

    pub(crate) fn machine(&self, id: i64) -> Result<Machine> {
        self.catalog_for(Some(id))?
            .machines
            .pop()
            .with_context(|| format!("unknown machine id {id}"))
    }

    fn catalog_for(&self, id: Option<i64>) -> Result<Catalog> {
        let version_support = if self.schema_version >= 2 {
            "assumed_mcje_version_support"
        } else {
            "NULL"
        };
        let designer_column = designer_storage_name(self.schema_version);
        let verified = match self.schema_version {
            8.. => "COALESCE(verified,'{}')",
            7 => "json_object('movement_modes',json(COALESCE(verified_movement,'[]')))",
            _ => "'{}'",
        };
        let engine_results = if self.schema_version >= 9 {
            "COALESCE(engine_results,'{}')"
        } else {
            "'{}'"
        };
        let mut statement=self.connection.prepare(&format!("SELECT json_object('id',id,'name',name,'original_filename',original_filename,
            'original_format',original_format,'original_sha256',original_sha256,'source_data_version',source_data_version,
            'assumed_mcje_version_support',{version_support},
            'creation_date',creation_date,'source_url',source_url,'designers',json('[]'),
            'size_x',size_x,'size_y',size_y,'size_z',size_z,'block_count',block_count,
            'block_palette',json(block_palette),'movement_modes',json(movement_modes),
            'thumbnail_url','','viewer_url','','original_url','','exports',json('[]'),'verified',json({verified}),'engine_results',json({engine_results})),
            json({designer_column}),ir FROM flying_machines WHERE id=COALESCE(?1,id) ORDER BY id"))?;
        let mut catalog = Catalog {
            designers: self.designers()?,
            stats: stats::stat_infos(),
            ..Catalog::default()
        };
        let designers: BTreeMap<_, _> = catalog.designers.iter().map(|d| (d.id, d)).collect();
        let mut rows = statement.query([id])?;
        while let Some(row) = rows.next()? {
            let mut machine: Machine = serde_json::from_str(&row.get::<_, String>(0)?)?;
            let schematic = from_snapshot(row.get_ref(2)?.as_blob()?)
                .with_context(|| format!("decode snapshot for machine {}", machine.id))?;
            ensure!(
                machine.block_count == machine.block_palette.iter().map(|entry| entry.count).sum::<u32>(),
                "occupied block count differs from the palette for machine {}", machine.id
            );
            machine.block_count = counts::block_count(&machine.block_palette);
            machine.entity_count = Some(counts::entity_count(&schematic));
            machine.direction_count = fmdb_core::direction_count(&machine.movement_modes);
            machine.movement_mode_count = fmdb_core::movement_mode_count(&machine.movement_modes);
            machine.minimal_push_limit = fmdb_core::minimal_push_limit(&machine.movement_modes);
            let designer_ids: Vec<i64> = serde_json::from_str(&row.get::<_, String>(1)?)?;
            for id in designer_ids {
                let &profile = designers
                    .get(&id)
                    .with_context(|| format!("missing designer {id}"))?;
                machine.designers.push(profile.clone());
            }
            machine.thumbnail_url = format!("/files/{}/thumbnail.webp", machine.id);
            machine.viewer_url = format!("/files/{}/viewer.litematic", machine.id);
            machine.original_url =
                format!("/files/{}/original.{}", machine.id, machine.original_format);
            catalog.machines.push(machine);
        }
        Ok(catalog)
    }
    fn designers(&self) -> Result<Vec<Designer>> {
        let table = designer_storage_name(self.schema_version);
        let youtube_columns = designer_youtube_columns(self.schema_version);
        let dc_user_id = designer_discord_id_column(self.schema_version);
        let display_name = designer_display_name_column(self.schema_version);
        let mut statement = self.connection.prepare(&format!(
            "SELECT id, dc_username, dc_name, mc_uuid, mc_name, {youtube_columns},
                    {dc_user_id}, {display_name}, avatar IS NOT NULL FROM {table} ORDER BY id"
        ))?;
        let rows = statement.query_map([], |row| {
            let id: i64 = row.get(0)?;
            let has_avatar: bool = row.get(9)?;
            Ok(Designer {
                id,
                dc_username: row.get(1)?,
                dc_name: row.get(2)?,
                mc_uuid: row.get(3)?,
                mc_name: row.get(4)?,
                youtube_name: row.get(5)?,
                youtube_username: row.get(6)?,
                dc_user_id: row.get(7)?,
                display_name: row.get(8)?,
                avatar_url: has_avatar.then(|| format!("/files/designers/{id}.webp")),
            })
        })?;
        Ok(rows.collect::<rusqlite::Result<_>>()?)
    }
    pub(crate) fn designer_avatars(&self) -> Result<Vec<(i64, Vec<u8>)>> {
        let table = designer_storage_name(self.schema_version);
        let mut statement = self.connection.prepare(&format!(
            "SELECT id, avatar FROM {table} WHERE avatar IS NOT NULL"
        ))?;
        let rows = statement.query_map([], |row| Ok((row.get(0)?, row.get(1)?)))?;
        Ok(rows.collect::<rusqlite::Result<_>>()?)
    }
    pub(crate) fn resolve_designer_ids(&self, metadata: &Metadata) -> Result<Vec<i64>> {
        let mut ids = Vec::new();
        for input in &metadata.designers {
            let profile = input.profile();
            let id = match_designer(&self.connection, self.schema_version, &profile)?
                .with_context(|| format!("no designer matches {profile:?}"))?;
            if !ids.contains(&id) {
                ids.push(id);
            }
        }
        Ok(ids)
    }
    pub fn open_problems(&self) -> Result<Vec<OpenProblem>> {
        if self.schema_version < 11 {
            return Ok(Vec::new());
        }
        let mut statement = self
            .connection
            .prepare("SELECT id, solved, difficulty FROM open_problems ORDER BY id")?;
        let rows = statement.query_map([], |row| {
            Ok(OpenProblem {
                id: row.get(0)?,
                solved: row.get(1)?,
                difficulty: row.get(2)?,
            })
        })?;
        Ok(rows.collect::<rusqlite::Result<_>>()?)
    }
    pub fn timeline_events(&self) -> Result<Vec<TimelineEvent>> {
        if self.schema_version < 3 {
            return Ok(Vec::new());
        }
        let mut statement = self.connection.prepare(
            "SELECT title, occurred_at, date_precision, description, source_url
             FROM timeline_events ORDER BY occurred_at, id",
        )?;
        let rows = statement.query_map([], |row| {
            Ok(TimelineEvent {
                title: row.get(0)?,
                occurred_at: row.get(1)?,
                date_precision: row.get(2)?,
                description: row.get(3)?,
                source_url: row.get(4)?,
            })
        })?;
        Ok(rows.collect::<rusqlite::Result<Vec<_>>>()?)
    }
    pub fn blobs(&self, id: i64) -> Result<Blobs> {
        let reimport_locked = if self.schema_version >= 12 {
            "reimport_locked"
        } else {
            "0"
        };
        let optimization = if self.schema_version >= 15 {
            "optimization_json, optimized_ir"
        } else {
            "NULL, NULL"
        };
        self.connection
            .query_row(
                &format!(
                    "SELECT original_file, ir, isometric, viewer, metadata_json, source_path,
                            pipeline_revision, max_ticks, {reimport_locked}, {optimization}
                     FROM flying_machines WHERE id=?1"
                ),
                [id],
                |row| {
                    Ok(Blobs {
                        original: row.get(0)?,
                        ir: row.get(1)?,
                        isometric: row.get(2)?,
                        viewer: row.get(3)?,
                        metadata: row.get(4)?,
                        source_path: row.get(5)?,
                        pipeline_revision: row.get(6)?,
                        max_ticks: row.get(7)?,
                        reimport_locked: row.get(8)?,
                        optimization: row.get::<_, Option<String>>(9)?
                            .map(|json| serde_json::from_str(&json)).transpose()
                            .map_err(|error| rusqlite::Error::FromSqlConversionFailure(9, rusqlite::types::Type::Text, Box::new(error)))?,
                        optimized_ir: row.get(10)?,
                    })
                },
            )
            .with_context(|| format!("unknown machine id {id}"))
    }
    pub fn prune_to(&mut self, hashes: &[String]) -> Result<()> {
        let tx = self.connection.transaction()?;
        tx.execute_batch("CREATE TEMP TABLE keep_hashes(hash TEXT PRIMARY KEY);")?;
        for hash in hashes {
            tx.execute("INSERT INTO keep_hashes VALUES(?1)", [hash])?;
        }
        tx.execute("DELETE FROM flying_machines WHERE original_sha256 NOT IN (SELECT hash FROM keep_hashes)",[])?;
        tx.execute_batch("DROP TABLE keep_hashes;")?;
        tx.commit()?;
        Ok(())
    }
}

fn designer_storage_name(schema_version: i32) -> &'static str {
    if schema_version >= 6 {
        "designers"
    } else {
        "authors"
    }
}

fn designer_discord_id_column(schema_version: i32) -> &'static str {
    if schema_version >= 6 {
        "dc_user_id"
    } else {
        "NULL AS dc_user_id"
    }
}

fn designer_youtube_columns(schema_version: i32) -> &'static str {
    if schema_version >= 5 {
        "youtube_name, youtube_username"
    } else {
        "NULL AS youtube_name, NULL AS youtube_username"
    }
}

fn designer_display_name_column(schema_version: i32) -> &'static str {
    if schema_version >= 17 {
        "display_name"
    } else {
        "NULL AS display_name"
    }
}

fn match_designer(
    connection: &Connection,
    schema_version: i32,
    profile: &DesignerProfile,
) -> Result<Option<i64>> {
    profile.validate()?;
    let table = designer_storage_name(schema_version);
    let youtube_columns = designer_youtube_columns(schema_version);
    let dc_user_id = designer_discord_id_column(schema_version);
    let display_name = designer_display_name_column(schema_version);
    let mut statement = connection.prepare_cached(&format!(
        "SELECT id FROM (
            SELECT id, dc_username, dc_name, mc_name, {youtube_columns}, {dc_user_id}, {display_name}
            FROM {table}
         )
         WHERE dc_username=?1 OR dc_name=?2 OR mc_name=?3 OR youtube_name=?4 OR youtube_username=?5
               OR dc_user_id=?6 OR display_name=?7
         ORDER BY id LIMIT 2"
    ))?;
    let mut rows = statement.query(params![
        profile.dc_username,
        profile.dc_name,
        profile.mc_name,
        profile.youtube_name,
        profile.youtube_username,
        profile.dc_user_id,
        profile.display_name,
    ])?;
    let first = rows.next()?.map(|row| row.get::<_, i64>(0)).transpose()?;
    if let (Some(first), Some(second)) = (first, rows.next()?) {
        let second: i64 = second.get(0)?;
        anyhow::bail!("more than one designer matches {profile:?} (IDs {first} and {second})");
    }
    Ok(first)
}

fn store_designer_ids(tx: &Connection, metadata: &Metadata) -> Result<String> {
    let mut ids = Vec::new();
    for input in &metadata.designers {
        let profile = input.profile();
        let values = params![
            profile.dc_username,
            profile.dc_name,
            profile.mc_name,
            profile.youtube_name,
            profile.youtube_username,
            profile.dc_user_id,
            profile.display_name,
        ];
        let id = if let Some(id) = match_designer(tx, SCHEMA_VERSION, &profile)? {
            tx.execute(
                "UPDATE designers SET dc_username=coalesce(dc_username,?1), dc_name=coalesce(dc_name,?2),
                    mc_name=coalesce(mc_name,?3), youtube_name=coalesce(youtube_name,?4),
                    youtube_username=coalesce(youtube_username,?5), dc_user_id=coalesce(dc_user_id,?6),
                    display_name=coalesce(display_name,?7)
                 WHERE id=?8 AND (
                    (dc_username IS NULL AND ?1 IS NOT NULL) OR (dc_name IS NULL AND ?2 IS NOT NULL)
                    OR (mc_name IS NULL AND ?3 IS NOT NULL) OR (youtube_name IS NULL AND ?4 IS NOT NULL)
                    OR (youtube_username IS NULL AND ?5 IS NOT NULL) OR (dc_user_id IS NULL AND ?6 IS NOT NULL)
                    OR (display_name IS NULL AND ?7 IS NOT NULL)
                 )",
                params![
                    profile.dc_username,
                    profile.dc_name,
                    profile.mc_name,
                    profile.youtube_name,
                    profile.youtube_username,
                    profile.dc_user_id,
                    profile.display_name,
                    id,
                ],
            )?;
            id
        } else {
            tx.execute(
                "INSERT INTO designers(dc_username, dc_name, mc_name, youtube_name, youtube_username, dc_user_id, display_name)
                 VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7)",
                values,
            )?;
            tx.last_insert_rowid()
        };
        if !ids.contains(&id) {
            ids.push(id);
        }
    }
    Ok(serde_json::to_string(&ids)?)
}

fn store_optimized_publication(connection: &Connection, id: i64, publication: &Publication) -> Result<()> {
    validate_thumbnail(&publication.isometric)?;
    connection.execute(
        "INSERT INTO optimized_publication(machine_id, stats_json, viewer, isometric) VALUES(?1,?2,?3,?4)
         ON CONFLICT(machine_id) DO UPDATE SET stats_json=excluded.stats_json, viewer=excluded.viewer, isometric=excluded.isometric",
        params![id, serde_json::to_string(&publication.stats)?, publication.viewer, publication.isometric],
    )?;
    Ok(())
}

pub fn validate_thumbnail(bytes: &[u8]) -> Result<()> {
    ensure!(
        bytes.len() > 12 && &bytes[0..4] == b"RIFF" && &bytes[8..12] == b"WEBP",
        "thumbnail is not WebP"
    );
    let image = image::load_from_memory_with_format(bytes, image::ImageFormat::WebP)
        .context("decode thumbnail")?;
    ensure!(
        image.width() == 640 && image.height() == 480,
        "thumbnail must be 640x480"
    );
    Ok(())
}
