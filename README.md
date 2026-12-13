# Flying Machine DB

A GitOps archive for Minecraft Java Edition flying machines. Rust computes and
stores archive records in SQLite; an HTML/CSS interface, Rust WebAssembly filters,
and schematic-renderer provide a static, server-free website.

## Setup

Install Rust 1.96.0, a C++17 toolchain (Visual Studio C++ Build Tools on Windows,
plus LLVM/Clang on Windows, or GCC/Clang on Linux), Node.js 24+, pnpm 11.20.0, Python 3, and wasm-pack 0.13.1.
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

Place new machines anywhere under `catalog/`. After successful preparation,
`import` and `sync` move each schematic and its same-stem JSON sidecar into:

```text
catalog/<version>/<directions>/<archive name> by <designers> [FM-<id>].<format>
```

Version folders are `b1.7`, `1.5`, `1.8`, `1.11`, `1.12`, `1.13`, and `1.15`.
Each contains `unidirectional` (one direction), `bidirectional` (two), and
`multidirectional` (three or more), using `direction_count`, not movement-mode
count. Empty folders are created by the importer. The stable suffix is the
machine's SQLite ID, so different machines can share a display name and authors.
For example:

```text
catalog/1.11/multidirectional/Quadridirectional Horizontal 1.429 blocks per s by MythicalPingu [FM-358].litematic
```

Designer names follow the website's display-name priority, with multiple names
separated by commas and `Unknown designer` when no credit is available.
`blocks/s` becomes `blocks per s`; Windows-reserved filename characters become
underscores, and long titles are shortened while retaining the ID and extension.
The original upload filename and original bytes remain in the archive. Existing
cached machines are organized without repeating simulations or rendering.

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

For machines that need specific startup actions, add an optional `starting_sequence`
to the same sidecar. Each inner array describes one independent startup trial.

```json
{
  "starting_sequence": [
    [
      { "tick": 0, "action": "update", "pos": [3, 1, 1] },
      { "tick": 0, "action": "update", "pos": [4, 1, 1] }
    ],
    [
      { "tick": 0, "action": "update", "pos": [1, 1, 1] }
    ]
  ]
}
```

`tick` is an absolute number of game ticks since startup (20 ticks per second).
`pos` is `[x, y, z]` relative to the minimum occupied corner of the imported
machine. This coordinate frame stays fixed while the machine moves. Steps run in
tick order; equal-tick steps run in JSON order without advancing the simulation,
so the first trial triggers both of its observers at tick 0. `update` delivers a neighbor
update to an ordinary block, or a sensing-face change notification to an observer.

`power` supplies external redstone power of strength 15 to the specified cell for
an explicit nonnegative `duration`, in game ticks. For example,
`{ "tick": 4, "action": "power", "pos": [2, 0, 1], "duration": 2 }`
powers that cell from tick 4 until tick 6. Power stays at the specified position;
it does not follow a moving block. Solid blocks can conduct this power to their
neighbors, and overlapping pulses at the same position keep it powered until all
of them end. No temporary blocks are added to the schematic.

`duration: 0` performs a zero-tick pulse: power on, process queued piston/block
events, power off, then process the resulting block events, all without advancing
game time, scheduled ticks or moving-piston animation. This allows a piston to
extend and retract in the same game tick. It differs from applying both power
edges before any piston event can execute, which can cancel the extension.
For example, `5bps2.litematic` starts with
`{ "tick": 0, "action": "power", "pos": [1, 1, 0], "duration": 0 }`.
Power from the machine itself is still honored; ending an external pulse does
not override its own redstone sources.

A nonempty list replaces automatic single-block startup trials. Omit the field or
use an empty array to keep automatic discovery. Existing flat arrays of steps
still specify one trial. All engines and transformation checks run each sequence
in a fresh world, transforming its positions with the blocks.
Acceptance still requires a complete, self-sustaining moving cycle after the
last step and the end of every power pulse. Each sequence must have 1–256 steps,
coordinates within -1024..1024, and finish before `--max-ticks`.
Editing or removing a sequence recomputes simulations while preserving the ID.

```sh
cargo run -p fmdb-native -- import catalog
cargo run -p fmdb-native -- verify catalog
```

Preparation, independent activations and transformation checks share a CPU worker
pool, using all available logical CPUs by default. Set `--jobs` to limit it, for example
`cargo run -p fmdb-native -- import catalog --jobs 4` (`--jobs 1` runs serially).
Database writes, thumbnail rendering and source-file moves remain ordered, so IDs,
duplicate detection and rollback do not depend on worker scheduling. Simulation
workers can each use about 100 MiB or more; lower `--jobs` to reduce memory use.

Imports check the SHA-256 hashes of each schematic and its JSON sidecar. An
unchanged schematic reuses its stored simulation and generated files. Descriptive
sidecar edits and removals update only SQLite metadata and preserve the machine ID;
changes to `starting_sequence` trigger preparation.
New schematic bytes, a different simulation budget, or a generation pipeline
change trigger preparation. Moves and renames preserve IDs and cached results.
Designer metadata edits can also rename the organized source and sidecar.
Failures leave existing records intact, continue to other files, print
diagnostics, and produce a failing exit status. Duplicate input bytes in one
directory are rejected. Destination collisions are rejected without overwriting
files; schematics sharing one sidecar are rejected before moving either source.

Set `flying_machines.reimport_locked` to `1` for a saved machine to keep its
simulation results and generated files across imports and syncs of the same
schematic bytes. Descriptive metadata and source paths can still be updated.
Set the field to `0` before changing its `starting_sequence` or regenerating
its results. Verification checks the source bytes, path, sidecar and thumbnail
for locked machines and skips regeneration.

Use `sync` after intentionally deleting source files from the catalog.

```sh
cargo run -p fmdb-native -- sync catalog
```

`sync` stages a database copy, preserves known IDs, removes records missing from
the source directory, and replaces the committed database only after every input
succeeds. If sync fails, source-file and sidecar moves are also rolled back.
`verify` opens the database read-only and compares semantic content,
recomputed statistics, IR, viewer files, thumbnail pixels, and SQLite integrity.
`--skip-render` omits only fresh thumbnail generation for faster local checks.
Static generation also removes previously advertised downloads for deleted
records or unavailable export pairs, while preserving unrelated output files.

## Movement classification

The normalized machine preserves supported functional blocks. Eligible passive
materials become cobblestone or glass. Plain and stained terracotta become cobblestone,
glazed terracotta becomes orange glazed terracotta, and trapdoors become iron
trapdoors. Original file bytes are retained separately. TNT, sand, anvils, primed TNT,
falling sand/anvil entities and empty/chest/hopper/furnace minecarts are passed to
Dryhb's engines, including piston interactions with entities. Other entities,
block-entity data, fluids/waterlogging and unsupported mechanics fail explicitly. Conflicting occupied
regions are rejected; negative Litematica dimensions and offsets are honored.

Assumed MCJE version support is estimated from the source blocks before material
normalization. The last matching rule in version order supplies the label,
starting at `Beta 1.7+`. Each catalog preset includes the selected version
label and all earlier labels. Glazed terracotta sets a minimum of `1.12+`;
ordinary terracotta does not raise the version label. Sources assumed to support
1.12 or earlier use Xcom's 1.12.2 engine for admission, statistics and transformation
masks. If they contain TNT, sand, anvils or supported entities, Dryhb's 1.12.2 engine
supplies those results instead and Xcom is skipped. Sources labeled 1.13+ or newer
use Dryhb's 26.3 engine and skip both 1.12 engines. Honey is preserved for simulation.

Limits are 16 MiB compressed input, 64 MiB decompressed NBT, 32,768 occupied
blocks, 1,024 blocks per horizontal axis, and 256 blocks in height. The normalized
bounding volume must fit the 4,194,304-cell decode limit for export verification.
Xcom accepts up to 128 occupied blocks in height to keep trials in the interior
of the 1.12.2 world. Dryhb's 1.8.9 and 1.12.2 engines use a 192-block box, and
its 1.15.2 and 26.3 engines use a 208-block box. Both sizes reserve a six-block
margin on each face. FMDB skips transformations that exceed the selected box.
The default simulation budget is 6,000
game ticks per independent activation, configurable with `--max-ticks`. Budget
exhaustion rejects the machine rather than silently clearing unknown mask bits.

Without a `starting_sequence`, every piston receives independent natural-update
and starting-power trials; each observer receives one front-change notification. Starting power is a single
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
viewed along the movement vector. A slime or honey block contributes its own cell and its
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

## Verified stats and simulator engines

All three engines live under `vendor/engines/`: `xcom-1.12.2`, `dryhb-1.12.2` and
`dryhb-26.3`. Each has unchanged `upstream/` sources with a pinned manifest,
fmdb-owned `adapter/` code, and a `model.json` capability description. Dryhb's
engines come from https://github.com/Dryhb/Lean-MineCraft-Model. See
[`vendor/engines/README.md`](vendor/engines/README.md) for the layout and upgrade workflow.

The application calls the shared `Engine` API in `crates/fmdb-native/src/engine/`.
Each private wrapper maps fmdb blocks and converts engine output into the same
`Trial`. The engine selected from the source's assumed version and mechanics
determines admission, the stored movement modes and the 48-transformation mask.
Other applicable engines check the imported orientation, replaying its starting
sequence or independently trying each observer trigger, piston update and piston
power pulse. Automatic pulse mapping follows each engine's implementation; those
trials are not strictly identical across engines.

`stats.rs` defines cross-engine statistics (movement modes, minimum push limit and
pinhole size) and static statistics (block count, computed by fmdb). An engine verifies
a cross-engine statistic when it finds every stored mode with matching displacement,
period and statistic value. Additional modes are retained but do not invalidate
verification. Pinhole geometry is computed by shared fmdb code, not independently by
three implementations. A failed activation is recorded as a diagnostic; disagreement
does not reject an otherwise valid machine. Skipped engines are recorded explicitly
and never credited with verification. An unavailable engine is an import error.

The database stores `verified` (statistic ID to confirming engine labels) and
`engine_results` (engine label to code revision, measured modes and activation errors).
Imports reuse results whose engine revision, pipeline and tick budget still match;
`verify` always measures again. Files, engines, activations and transformations share
the same worker limit. Parallel Dryhb 26.3 trials use reusable helper processes,
each with an independent copy of the engine's global state. A single-worker run
uses the linked engine directly.

All engines build on Windows/MSVC, Linux and macOS. Windows uses clang-cl for Dryhb's
GNU C extensions with Visual Studio's C++ tools and Windows SDK. Native helpers are
embedded in the CLI and extracted into private temporary directories at runtime;
it does not depend on the build directory. `FMDB_ENGINE_CC` can override the Dryhb
compiler. Builds never download engine sources.

Both Dryhb integrations temporarily ignore landing damage and anvil wear while
measuring movement. Adapter patches apply this policy to build-directory copies;
the pinned upstream files remain unchanged. Collisions and falling motion are
preserved. Explosions and other out-of-scope mechanics remain explicit failures.

The **Simulator engines** page (`/?page=engines`; old `/?page=models` links still work)
compares capabilities and catalog results. Machine pages show per-statistic engine
results in a collapsed **Verification** section below assumed MCJE version support.

Compare the engines without changing the database:

```sh
cargo run --release --example engines_probe -- schemas/test_engine_2.schematic 6000 [engine ...]
```

Engine IDs are the directory names above; the old `upstream`, `MC1.12/Core_tnt` and
`MC26.3/Core_tnt` arguments remain aliases. Set `PULSE=1` to probe starting power pulses.
After engine or wrapper changes, run `pnpm catalog:sync` to refresh cached results.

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

The viewer, thumbnails, and generated exports use normalized blocks. The viewer
and thumbnails also draw saved minecarts (empty, chest, hopper, and furnace),
primed TNT, and falling blocks at their schematic positions. Minecarts retain
their saved rotation, and falling blocks use their saved block state.
Thumbnails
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
gameplay compatibility; see each machine's verification results for simulated versions.

### Open problems

Add one Markdown file per problem in [`web/open-problems/`](web/open-problems/).
Use the problem's numeric ID as its filename, such as `12.md`, start with an
`#` heading for the title, and include a `## Goal` section. The site lists the
problems in ID order at `/open-problems`, with a shortened Goal preview, and
uses the filename for the detail URL, such as `/open-problems/12`.

Solved status and difficulty live in the SQLite `open_problems` table, keyed by
the same ID. Difficulty is an integer from 0 to 100; `solved` is 0 or 1. Add a
row for each new problem and commit the updated `data/fmdb.sqlite3`:

```sql
INSERT INTO open_problems (id, solved, difficulty) VALUES (12, 0, 50);
UPDATE open_problems SET solved = 1 WHERE id = 12;
```

Run `cargo run --locked -p fmdb-native -- build-site --out .cache/site` after
updating the database. This exports problem metadata in `catalog.json` and
publishes [`web/join.txt`](web/join.txt) at `/join.txt`. The copy section on
`/open-problems` links agents to these instructions. Lean proofs go to
[Lean MineCraft Model](https://github.com/Dryhb/Lean-MineCraft-Model); working
engines go to this repository via pull request.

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
