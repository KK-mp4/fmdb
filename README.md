# Flying Machine DB

A GitOps archive for Minecraft Java Edition flying machines. Rust computes and
stores archive records in SQLite; an HTML/CSS interface, Rust WebAssembly filters,
and schematic-renderer provide a static, server-free website.

## Setup

Install Rust 1.96.0, a C++17 toolchain (Visual Studio C++ Build Tools on Windows,
or GCC/Clang on Linux), Node.js 24+, pnpm 11.20.0, Python 3, and wasm-pack 0.13.1.
The Rust toolchain file includes `wasm32-unknown-unknown`. No CMake is required.

```sh
pnpm install --frozen-lockfile
pnpm exec playwright install chromium
pnpm assets
```

Linux browser dependencies can be installed with
`pnpm exec playwright install --with-deps chromium`. On Windows, use `pnpm.cmd`
if PowerShell's script policy prevents the pnpm PowerShell shim from loading.
If your environment supplies a custom `SSL_CERT_FILE`, point Cargo's
`CARGO_HTTP_CAINFO` at the same trusted bundle. Asset preparation uses that
certificate bundle without disabling TLS verification.
`pnpm assets` overlays `resource-packs/programmer-art.zip` onto the pinned vanilla
pack, retaining the supplied Vanilla Tweaks observer and sticky-piston details.
The ZIP has `pack.mcmeta` and `assets/` at its root. Run asset preparation again
after changing it. The combined pack is bundled by Vite for both live previews
and thumbnail rendering; a content-based pack name prevents stale browser packs
from hiding texture changes. Credits are preserved in the ZIP and
`THIRD_PARTY_NOTICES.md`.

## Contributing machines

`catalog/` contains publishable source files. Commit changes there **and** the
generated `data/fmdb.sqlite3`. `schemas/` is a regression corpus, not the
production source directory. Source files may be `.schematic`, `.schem`, or
`.litematic`; `.nbt` is deferred.

The database requires SQLite 3.45+ for JSONB and validation flags. The CLI bundles
a compatible SQLite; use `fmdb list` or a recent SQLite tool for inspection.

An optional same-stem `.json` sidecar accepts:

```json
{
  "designers": [{ "dc_username": "skyepk" }],
  "creation_date": "2022-04-24 04:17:00+03:00",
  "source_url": "https://example.com/original-post"
}
```

Each designer may be a Discord username string or an object with at least one of
`youtube_name`, `dc_name`, `mc_name`, `youtube_username`, `dc_username`, and
`dc_user_id`. Supply `dc_user_id` as a string of digits for a direct Discord
profile link. The Designers page uses `youtube_username` for the YouTube handle
and `mc_uuid` or `mc_name` for NameMC.
The importer matches exact values in the corresponding SQLite columns. If the
fields match more than one designer, the import fails for that schematic. A unique
match reuses the designer and fills missing fields from the sidecar. If none match,
the importer creates a designer from the supplied fields. The sidecar and its
top-level fields are optional. No designers, timestamps, or URLs are inferred from
embedded schematic credits or filesystem dates. Machine names are generated from
verified movement modes, orientation, and the fastest Manhattan speed at 20 ticks
per second. Machines with movement along multiple axes in a single mode are
labeled diagonal. Dates must include a timezone. RFC 3339 is also accepted.
SQLite stores UTC seconds.

```sh
cargo run -p fmdb-native -- import catalog
cargo run -p fmdb-native -- verify catalog
```

Imports check the SHA-256 hashes of each schematic and its JSON sidecar. An
unchanged schematic reuses its stored simulation and generated files. Sidecar
edits and removals update only SQLite metadata and preserve the machine ID.
New schematic bytes, a moved or renamed source, a different simulation budget,
or a generation pipeline change trigger preparation. Renames preserve IDs.
Failures leave existing records intact, continue to other files, print
diagnostics, and produce a failing exit status. Duplicate input bytes in one
directory are rejected.

Use `sync` after intentionally deleting source files from the catalog.

```sh
cargo run -p fmdb-native -- sync catalog
```

`sync` stages a database copy, preserves known IDs, removes records missing from
the source directory, and replaces the committed database only after every input
succeeds. `verify` opens the database read-only and compares semantic content,
recomputed statistics, IR, viewer files, thumbnail pixels, and SQLite integrity.
`--skip-render` omits only fresh thumbnail generation for faster local checks.
Static generation also removes previously advertised downloads for deleted
records or unavailable export pairs, while preserving unrelated output files.

## Movement classification

The normalized machine preserves supported functional blocks. Eligible passive
materials become stone or glass, plain and stained terracotta become cyan
terracotta, and trapdoors become iron trapdoors. Original file
bytes are retained separately. Entities, block-entity data, fluids/waterlogging,
falling blocks, and unsupported mechanics fail explicitly. Conflicting occupied
regions are rejected; negative Litematica dimensions and offsets are honored.

Assumed MCJE version support is estimated from the source blocks before material
normalization. The last matching rule in version order supplies the label,
starting at `Beta 1.7+`. Each catalog preset includes the selected version
label and all earlier labels. The simulator uses Java 1.12.2 mechanics,
so a source containing honey still fails movement verification.

Limits are 16 MiB compressed input, 64 MiB decompressed NBT, 16,384 occupied
blocks, and 256 blocks per occupied axis. Simulation additionally limits the
occupied height to 128 blocks to keep trials in the interior of the 1.12.2 world.
The default simulation budget is 6,000
game ticks per independent activation, configurable with `--max-ticks`. Budget
exhaustion rejects the machine rather than silently clearing unknown mask bits.

Every piston receives independent natural-update and starting-power trials;
each observer receives one front-change notification. Starting power is a single
two-game-tick pulse using the upstream simulator's trigger implementation. It is
removed before accepting a self-sustaining cycle and is part of exact-state
comparison while active. Every trial starts from a fresh world. Tests run in the
interior of the 1.12.2 world height, away from immediate height-boundary effects.

A mode stores `(x, y, z, cycle_gt, transformation_mask)` alongside its pinhole
size and push limit. Startup may change operating states. Acceptance requires
exact runtime-state recurrence under a nonzero
translation, including ordered event queues, scheduled tick delays, and moving
piston phases. All original persistent machine blocks and their orientations
must survive; piston heads/placeholders are derived parts of the mechanism.
Stationary launch structures prevent full-world translation and cannot qualify.
Hashes never substitute for exact state equality.

Pinhole size counts the distinct cells in the imported machine's footprint when
viewed along the movement vector. A slime block contributes its own cell and its
four neighbors in the projected grid. A piston contributes its own cell and the
cell in front of it. Projected cells shared by multiple blocks count once.
Diagonal modes project along their full movement vector onto the plane of the
two axes perpendicular to the dominant axis.

The push limit is the largest single successful piston
push or pull observed from activation through the end of one repeating cycle.
The machine's minimal push limit is the maximum across its modes in the
original orientation.

Mask format v1 uses identity at bit 0, the other 23 proper rotations sorted by
row-major matrix entries, then `rotation[i] * mirror-X` at bits 24–47. Matrices
act on column vectors. Each transformed trial must reproduce the original mode's
inverse-transformed displacement and duration. Unrepresentable states (such as
sideways rails) are incompatible. `transformations.json` publishes the full table.

The pinned Nucleation classic reader has an incomplete ID table. fmdb instead
uses Nucleation's complete vanilla flattening tables after bounded validation,
preserving observers, slime, rails, trapdoors, and piston metadata. Unknown legacy
IDs never silently become stone or air.

## Verified stats and simulation engines

A machine's movement modes, minimal push limit and pinhole size come from the pinned upstream simulator (Java 1.12.2, X-com's
C++). Each machine is also checked against two C engines of Minecraft piston machines from the Ultimate_Model project, copied
unchanged into `ai/engines/`: `MC1.12/Core_tnt` (1.12.2 rules) and `MC26.3/Core_tnt` (26.3 rules). Each engine folder has a
`README.md` with its blocks, input format and limits. fmdb never edits them; the translation from fmdb blocks lives in Rust
and in two small C files in `crates/fmdb-native/adapters/`.

There are two kinds of stat (`crates/fmdb-native/src/stats.rs`, list `STATS`):

- **Cross-engine stats** are measured by every engine and compared with the stored value: *movement modes*, *minimal push
  limit* and *pinhole size*. A new one is one line: an id, a label and a function that says whether what an engine found for a
  movement mode agrees with the stored mode (`CrossEngineStat::new`). Everything else is shared.
- **Static stats** are computed once by a fixed source and have no engine to compare with (for example *block count*, computed by
  fmdb): `StaticStat`.

How an engine is checked: with the machine in its stored orientation, every activation upstream tries is run on the engine (a
natural update of each piston and observer, and upstream's starting power pulse on each piston). A moving cycle that contains the
machine's original material (upstream's own rule) is a mode, identified by its shift and period; when several activations give the
same mode the push limit is the largest. An engine **verifies a stat** when, for every stored mode, it found that mode and the
stat's function agrees. The engines run in parallel, one thread each, and the activations of one engine run in parallel too (up to 4 at a time; the 26.3 engine serialises its own calls), in `stats::verify`:

| stat | agrees when the engine's value is |
|---|---|
| movement modes | found, with the same shift and period |
| minimal push limit | the same: the most blocks one piston move carried |
| pinhole size | the same, computed from the blocks and the engine's shift (`simulation::pinhole_size`) |

The result is stored with the machine as `verified`, one list of engine labels per stat (the upstream simulator is always in
the cross-engine lists), and the machine page lists every engine of every stat as **Verified** (green) or **Failed to verify**
(red). A red engine is information, not an import error: that engine did not reproduce the value. It may not support a block, may
overflow its fixed world, may reach an out-of-scope event, or may behave differently (the engines are different Minecraft
versions' rules, and the 1.12 engine does not follow upstream on a few machines).

Besides the verified lists, the database stores what each engine measured: column `engine_results` (migration 009), a JSON
object from engine label to `{revision, modes: [{x, y, z, cycle_gt, minimal_push_limit, pinhole_size}], errors: [strings]}`. The catalog
exposes it as `machine.engine_results`. `errors` has one entry per distinct failure message of the engine's activations (max 8). `revision` is the hash of the engine's code
(`Engine::revision()`: the engine's C files, fmdb's mapping and adapter, plus the shared `engine.rs`, `stats.rs` and `build.rs`).

**Engine models.** Each engine has a `model.json` next to its code (`ai/engines/MC1.12/Core_tnt/model.json`,
`ai/engines/MC26.3/Core_tnt/model.json`, `vendor/simulator/model.json`) describing what it simulates:

- `id` (must equal `Engine::id`), `name`, `game_version`, `summary`
- `properties`: key to string; the same keys in every file so the page can compare them
- `blocks`: the fmdb block names the mapping can feed it
- `features`: shared ids such as `pistons`, `honey`, `tnt`, each with `support` (`full`, `partial` or `none`) and a `note`
- `limits`

`Engine::model()` in `crates/fmdb-native/src/engine.rs` embeds the file, and `build-site` puts all models into `catalog.json`
(`models`). Adding an engine means adding its `model.json` too.

The website's **Models** page (nav entry "Models", `/?page=models`, `web/models.ts`) shows a card per engine with a Details
dropdown and an "Add to comparison" toggle, a Differences table with only what differs between the selected engines, and a table
of every catalog machine with, for each cross-engine stat, one column per selected engine showing that engine's result (green
matches the stored value, red does not; the first error message is shown on red movement cells). The header shows per engine
"agrees on N of M machines", and the checkbox 'Only machines where a selected engine disagrees' filters the rows.

The pulse is mapped per engine: 26.3 extends the piston with the engine's own extend step and then lets it settle on real
power; 1.12 uses the engine's `pulse` trigger, a redstone block in a free cell beside the piston. The push limit is counted by
the adapters, since the engines do not report it: both run the engine's tick phases with a block-event loop that counts the
moving blocks each event created.

**Adding a machine to the catalog needs no extra step.** `fmdb import catalog` verifies every new or changed machine
(`imported #12: ... verified: movement_modes 3/3, minimal_push_limit 3/3, ...`), `fmdb verify catalog` recomputes the results and
fails if the stored ones differ, and CI runs it. The check runs every activation on both engines, so importing takes roughly the
time of the slowest engine (a few minutes; about 5 for 37 machines). Both C engines are compiled by `cargo build` (GCC or Clang; CI builds them with `CC: gcc` and its step 'Engines are built and run' fails if they do not run; on MSVC they are unavailable
and import fails with a clear message). Each stored engine result carries the `revision` of its engine, so `import` measures a
machine again only on the engines whose revision changed and reuses the stored results for the others (only while the pipeline
revision and tick budget are unchanged; thumbnails are not regenerated). `verify` always measures everything again, since
reusing stored results would check nothing, and fails with 'movement engines changed; reimport' when stored revisions are stale.

| code | role |
|---|---|
| `crates/fmdb-native/src/engine.rs` | `Engine` enum: pick an engine (`Engine::ALL`, `id()`, `label()`, `FromStr`) and call `engine.trial(blocks, trigger, max_ticks, pulse)`; all return `simulation::Trial` (cycle, push limit, pinhole). Adding an engine is one variant plus one module. |
| `crates/fmdb-native/src/stats.rs` | the stats, the cross-engine builder and the verification (cached and parallelised); produces `verified` |
| `crates/fmdb-native/src/mc112_core_tnt.rs`, `adapters/mc112_core_tnt.c` | maps blocks to the 1.12 engine, runs its program (the engine's driver plus the push counter, compiled by `build.rs`) and finds the repeating cycle in the trace |
| `crates/fmdb-native/src/mc263_core_tnt.rs`, `adapters/mc263_core_tnt.c` | maps blocks to the 26.3 engine; the C file is compiled into fmdb and calls the engine directly |
| `ai/engines/MC1.12/Core_tnt/model.json`, `ai/engines/MC26.3/Core_tnt/model.json`, `vendor/simulator/model.json` | what each engine simulates (see Engine models above); embedded by `Engine::model()` |
| `web/models.ts` | the Models page: engine cards, differences table, per-engine results for every machine |
| `migrations/007_verified_movement.sql`-`010` | the `verified` (JSON object, stat id to engine labels) and `engine_results` columns (010 drops the old machine-wide `engines_revision`) |

Compare engines on a schematic (each prints `(status, start, period, shift, minimal push limit)` per piston and observer; `start`
is each engine's own tick numbering, so compare the rest; set `PULSE=1` for the starting power pulse):

```sh
cargo run --release --example engines_probe -- catalog/10gt.schematic 6000 [engine ...]
```

## Website and exports

```sh
pnpm build:wasm
pnpm catalog:sync
pnpm dev
```

The dev server prints its local URL. Run `pnpm catalog:sync` after changing catalog
files; this imports sources and refreshes the development site's static files.
The website uses `?id=<integer>` detail links. The interactive preview fills the
viewport below the pinned header while lightly darkened, blurred HTML panels
scroll over it. The camera frames the machine beside the panels and supports orbiting above,
beside, and below it. Narrow screens show the preview above the panels, with the
scene staying fixed as the details scroll. The viewer supports retrying a failed load.
An expandable download table below the details links directly to each supported
Minecraft version and file format; unavailable pairs have no download link.

The Timeline (`?page=timeline`) shows Minecraft milestones and machines with
known creation dates, oldest first. Machine thumbnails link to their detail pages.
Designers (`/designers`) ranks profiles by the number of machines credited to
each designer. Profiles at `/designers?id=<integer>` show account links and the
designer's contributions in archive order.

Configure the palette in `web/theme.css`. `--text`,
`--background`, `--primary`, `--secondary`, and `--accent` determine the interface
colors. The interactive and thumbnail renderers also read `--background`.
Header transparency and blur are set by `--header-background` and `--header-blur`;
detail overlays use `--overlay-background` and `--overlay-blur`.
After changing the palette, run `pnpm catalog:sync` to refresh stored thumbnails.

Custom milestones live in the SQLite `timeline_events` table. To add a milestone,
use SQLite 3.45+ to insert a row into `data/fmdb.sqlite3` and commit the updated
database.

```sql
INSERT INTO timeline_events (title, occurred_at, date_precision, description, source_url)
VALUES ('Event title', unixepoch('2020-01-15'), 'day', 'Optional context', NULL);
```

`occurred_at` stores UTC Unix seconds. Use `day` for dates stored at UTC midnight,
`minute` or `second` for timed events. For a timed event, pass `unixepoch` an
ISO timestamp with its original offset, such as `'2020-01-15T18:30:00-05:00'`.
Run `cargo run --locked -p fmdb-native -- build-site --out .cache/site` to refresh
the timeline in development.

The grid accepts GraphQL **filter objects**, executed by shared Rust code in the
browser. It is not an HTTP GraphQL service. For example:

```graphql
{
  designers: { some: { dc_username: { eq: "skyepk" } } }
  movement_modes: { some: { cycle_gt: { lte: 18 } } }
}
```

Numbers support `eq/ne/in/lt/lte/gt/gte`; strings also support
`contains/starts_with`. Nullable fields support `is_null`. Combine predicates
with `and/or/not`; collections support `some/none/every`; transformation masks
support `has_all/has_any`. Invalid filters retain the previous results.

The viewer, thumbnails, and generated exports use normalized blocks. Thumbnails
use the same renderer as the website, pinned Chromium, and fixed isometric
settings. Rendering waits for completed meshes and rejects blank output.
Minecraft texture atlases use sRGB color handling, preserving the original PNG
colors rather than brightening them a second time. Both thumbnails and the viewer
use the same lighting settings, with no filmic tone mapping or gamma post-effect.
Vanilla 1.20.4 assets and `.litematic` interchange avoid sharing incompatible
internal IR between independently versioned native/browser libraries.

```sh
cargo run -p fmdb-native -- export 1 --mc-version 1.12.2 --format litematic --output engine.litematic
cargo run -p fmdb-native -- list --filter '{ block_count: { lte: 32 } }'
cargo run -p fmdb-native -- analyze schemas
```

Initial target versions span 1.12.2–1.21.4 (the explicit list is in
`crates/fmdb-native/src/export.rs`). Each advertised download passes a loss check
and normalized block/state round trip. `.litematic` uses the correct versioned
header; `.schem` uses Sponge v2 and is offered from 1.13.2 onward. Legacy
`.schematic` is import-only. Export conversion availability does not certify
gameplay compatibility; movement is verified only for Java 1.12.2.

### Open problems

Add one Markdown file per problem in [`web/open-problems/`](web/open-problems/).
Start the file with an `#` heading for the title and use a lowercase,
hyphen-separated filename such as `faster-one-block-vertical-flight.md`.
The site lists the file at `/open-problems` and uses its filename for the detail
URL, such as `/open-problems/faster-one-block-vertical-flight`.

Keep images in the same folder or a subfolder and reference them with standard
Markdown syntax, such as `![Vertical engine](images/vertical-engine.webp)`.
The development server and production build discover the files automatically.

## Verification and deployment

```sh
cargo test --workspace --locked
pnpm build
pnpm exec tsc --noEmit
pnpm test:browser
pnpm package:vercel
```

CI performs native and browser regression tests, verifies source/SQLite
consistency, and builds static artifacts. Configure `VERCEL_TOKEN` as a GitHub
secret, and `VERCEL_ORG_ID` / `VERCEL_PROJECT_ID` as repository variables to deploy
validated pushes to `main`. Pull requests do not receive deployment secrets.
Without credentials, CI still produces a downloadable deployment artifact.

There is no runtime database service or write endpoint. SQLite is the archive
store; builds extract catalog JSON and lazy-loaded binary files. Generated web
assets and caches are ignored. The website includes corresponding source code.

To update the simulator:

```sh
cargo run -p fmdb-native -- simulator update --ref main
```

Only the simulator source subset is downloaded. The candidate must apply the
adapter hook and pass regression tests before sources/lockfile are replaced.
Normal builds never fetch upstream sources. Review the update and resync the
archive in the same PR. `cargo run -p fmdb-native --example probe -- <file>` prints
individual activation outcomes for debugging without database changes.

fmdb code is AGPL-3.0-only. See `LICENSE` and `THIRD_PARTY_NOTICES.md` for dependency
and schematic attribution.
