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

## Movement verification by several engines

A machine's movement modes come from the pinned upstream simulator (Java 1.12.2, X-com's C++). Each machine is also checked
against two C engines of Minecraft piston machines from the Ultimate_Model project, copied unchanged into `ai/engines/`:
`MC1.12/Core_tnt` (1.12.2 rules) and `MC26.3/Core_tnt` (26.3 rules). Each engine folder has a `README.md` with its blocks, input
format and limits. fmdb never edits them; the translation from fmdb blocks lives in Rust.

An engine **verifies** a machine when, for every stored movement mode, some activation (a natural update of a piston or observer, or upstream's starting power pulse on a piston) makes
that engine find a moving cycle with the same shift and period, and the cycle contains the machine's original material (the
same rule upstream applies). The result is a list of engine labels stored with the machine (`verified_movement`; the upstream
simulator is always in it), and the machine page lists every engine as **Verified** (green) or **Failed to verify** (red). A
red engine is information, not an import error. It means that engine could not reproduce the movement: it may not support
a block, may overflow its fixed world, may reach an out-of-scope event, or may behave differently. The pulse is
mapped per engine: 26.3 extends the piston with the engine's own extend step and then lets it settle on real power; 1.12 uses
the engine's `pulse` trigger, a redstone block in a free cell beside the piston.

**Adding a machine to the catalog needs no extra step.** `fmdb import catalog` runs the checks for every new or changed machine
(`imported #12: ... verified by <labels>`), `fmdb verify catalog` recomputes them and fails if the stored list differs, and CI
runs it. Both C engines are compiled by `cargo build` (GCC or Clang; on MSVC they are unavailable and import fails with a clear
message). Changing an engine, its mapping or the check changes `engines_revision`, so the next `import` repeats the checks
(without regenerating thumbnails).

| code | role |
|---|---|
| `crates/fmdb-native/src/engine.rs` | `Engine` enum: pick an engine (`Engine::ALL`, `id()`, `label()`, `FromStr`) and call `engine.trial(blocks, trigger, max_ticks, pulse)`; all return `simulation::Trial`. Adding an engine is one variant plus one module. |
| `crates/fmdb-native/src/movement_check.rs` | the verification rule above; produces `verified_movement` |
| `crates/fmdb-native/src/mc112_core_tnt.rs` | maps blocks to the 1.12 engine, runs its program (compiled by `build.rs`) and finds the repeating cycle in the trace |
| `crates/fmdb-native/src/mc263_core_tnt.rs`, `adapters/mc263_core_tnt.c` | maps blocks to the 26.3 engine; the C file is compiled into fmdb and calls the engine directly |
| `migrations/007_verified_movement.sql` | `verified_movement` (JSON list of labels) and `engines_revision` columns |

Compare engines on a schematic (each prints `(status, start, period, shift)` per piston and observer; `start` is each
engine's own tick numbering, so compare `period` and `shift`):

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
