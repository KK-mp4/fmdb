# Flying Machine DB implementation plan

## Goal and architecture

A PR-maintained archive of Minecraft Java flying machines, inspired by
https://redstonedb.com/. Commit publishable schematics and optional metadata in
`catalog/` together with `data/fmdb.sqlite3`. Files in `schemas/` are regression
inputs. The website is static and targets Vercel.

The Cargo workspace separates shared archive/filter/transform types, the native
CLI and import pipeline, and a small WASM filter library. The HTML/CSS interface
integrates schematic-renderer directly in its layout, without egui. JavaScript
tooling uses pnpm 11.20.0 exclusively.
Nucleation 0.14.1 and schematic-renderer 1.6.1 are pinned. fmdb code uses
AGPL-3.0-only; upstream simulator code retains its MIT license.

## Import and movement semantics

1. Recursively discover `.schematic`, `.schem`, and `.litematic` inputs. Parse an
   optional same-stem JSON sidecar; missing authors, date, and source stay unknown.
   Accept author username strings and `{dc_username: ...}` objects. Dates include
   timezone offsets and are stored as UTC Unix seconds. Display names default to
   filename stems. File bytes are identified by SHA-256.
2. Decode with allocation limits, respecting region offsets and negative sizes.
   Reject overlapping occupied cells with conflicting states, entities, block
   entity data, fluids/waterlogging, falling blocks, unsupported mechanics, and
   invalid extended-piston/head pairs. Use Nucleation's complete flattening table
   for legacy numeric IDs rather than its incomplete classic-name fallback table.
3. Preserve functional blocks and supported states before replacing eligible
   passive materials with glass/stone and trapdoors with iron trapdoors. Store the
   normalized palette and counts. Preserve the original input bytes separately.
4. Convert a clone to Java 1.12.2 and reject reported losses. Independently update
   every piston and notify every observer, starting from a fresh world each time.
   Also try one two-game-tick starting power pulse on each piston in a separate
   fresh world, using the upstream trigger implementation. Include active pulse
   state in snapshots; require movement to continue after the pulse ends.
5. Allow startup to change operating states such as piston extension or observer
   power. Require the complete persistent machine body to survive, with material
   and orientation preserved. Heads and moving placeholders are derived piston
   parts. A stationary launch structure prevents complete-world translation.
6. Find the shortest exact recurring runtime state under a nonzero translation.
   Include block states, ordered block events, relative scheduled-tick timing and
   tie order, and moving-piston phases. Hashes are never equality proof. Reject
   unresolved budgets rather than storing incomplete classification.
7. Discover `(x,y,z,cycle_gt)` modes in the original orientation. Evaluate all 48
   signed-permutation transforms, inverse-transforming measured displacement to
   match each original mode and its duration. Identity is bit 0; the other proper
   rotations are lexicographically sorted, followed by each rotation composed
   with an X reflection. Unrepresentable states are incompatible transforms.
8. Generate a normalized native IR, a versioned viewer `.litematic`, and an actual
   isometric WebP through pinned Chromium. Wait for completed meshes and reject
   blank output. Commit the entire record and newly created authors together.

Default limits: 16 MiB compressed input, 64 MiB decompressed NBT, 16,384 occupied
blocks, 128 blocks per occupied axis, 6,000 game ticks per activation, and 256 MiB
of exact-state history per trial. `--max-ticks` changes the tick budget. A failed
file leaves previous records intact; remaining files are processed, diagnostics
are printed, and the command returns a failing status.

The simulator source subset is vendored at a locked commit with per-file hashes.
The build applies a separate adapter hook to a build-directory copy. Updating the
simulator fetches only that subset, validates the hook and regression tests, and
replaces sources/provenance only after success.

## Storage, website, and export interfaces

`migrations/001_archive.sql` is the SQLite schema source; `erd.drawio` reflects it.
Original inputs, normalized IR, viewer files, WebP thumbnails, and optional author
avatars are BLOBs. Author IDs, block palettes, and movement modes use SQLite JSONB.
Records include source hashes, filenames, sizes/counts, and pipeline provenance.
Existing IDs survive metadata edits, renames, and complete rebuilds.

The CLI exposes `import`, atomic `sync`, read-only `verify`, `analyze`, `export`,
`list`, `build-site`, `assets prepare`, and `simulator update --ref ...`.

The website fetches catalog metadata and lazy binary assets extracted from SQLite;
it does not download the entire BLOB database. The grid accepts typed GraphQL
filter objects, evaluated locally by shared Rust code. Support boolean groups,
comparisons, author/mode/palette collection predicates, and 48-bit mask tests.
Invalid filters retain the previous results. Detail links use `?id=<integer>` and
support browser history. Show all available machine statistics beside a normalized
3D viewer, with a stacked narrow-screen layout and clear failure/empty states.

Thumbnails and the viewer share pinned official vanilla 1.20.4 assets and versioned
`.litematic` interchange, not internal IR between different library versions.
Interpret Minecraft PNG texture atlases as sRGB and use matching restrained
lighting in both paths. Size the viewer using its DOM container and ResizeObserver.
Test visible rendered geometry, high-DPI displays, orbit controls, and load retry.
Exports are precomputed for the explicit release/data-version matrix in
`export.rs`, initially spanning 1.12.2 to 1.21.4. Advertise only lossless conversions
that pass normalized block/state round trips. Offer `.litematic` and Sponge v2
`.schem` (from 1.13.2 onward); legacy `.schematic` remains import-only. Provide a
separate original-file download. File conversion availability does not establish
gameplay version compatibility: movement verification covers the 1.12.2 model.

## Acceptance and delivery

- Both sidecar-free `test_engine_1.schematic` and `test_engine_2.schematic` import
  with unknown metadata. The first has one movement mode; the second has opposite
  modes. These are user-confirmed Java 1.12.2 working designs.
- `cool_mann_vertical` and `dryhb_vertical` import via piston starting pulses,
  with upward cycles of 11 and 25 game ticks respectively.
- The original four samples have explicit regression outcomes. `Slimeless` imports;
  the other three currently fail complete-machine movement classification. Do not
  invent statistics or require unsupported samples to pass.
- Test exact queue ordering, startup-state handling, retained body identity,
  stationary/budget failures, legacy state fidelity, normalization exceptions,
  metadata parsing, transaction rollback, stable IDs, all transforms, high mask
  bits, and every advertised export version/format pair.
- Browser-test filtering, invalid-filter retention, detail navigation/history,
  preview errors, downloads, missing IDs, narrow screens, and load failures.
- CI verifies committed sources/SQLite, builds release WASM/static assets, and
  packages Vercel output. Publish only validated main-branch pushes when project
  credentials are configured. Include corresponding source with static output.

Defer `.nbt`, alternate simulators, and automatic gameplay-version ranges.
