# Simulator engines

All simulator integrations live here. Each engine has the same layout:

| Directory | Owner and purpose |
|---|---|
| `upstream/` | Unmodified upstream source, license and notices |
| `upstream.lock.json` | Repository, immutable commit and SHA-256 of every upstream file |
| `adapter/` | fmdb native bridge and any build-time patches |
| `model.json` | fmdb capability description shown on the Simulator engines page |

The engine directories are `xcom-1.12.2`, `dryhb-1.8.9`, `dryhb-1.12.2`, `dryhb-1.15.2` and `dryhb-26.3`.
`compat.h` supplies Windows library shims for the Dryhb adapters. GNU C extensions
are compiled with clang-cl on Windows/MSVC; GCC or Clang is used on Unix.

The application uses `crates/fmdb-native/src/engine/mod.rs`: `Engine::ALL`,
`id`, `model`, `revision` and `trial(blocks, trigger, max_ticks, pulse)`.
Every trial returns the same `Trial`. Engine-specific block mapping, native calls
and output decoding are private wrappers in `engine/xcom.rs`, `dryhb18.rs`, `dryhb112.rs`,
`dryhb115.rs` and `dryhb263.rs`. Classification, geometry, statistics, caching and the website do
do not need to understand upstream data structures. Each `model.json` identifies its exact target
release with `game_version_id`. Import checks the saved orientation in every simulator at or above
the normalized build's assumed minimum release. The preferred simulator supplies the published modes
and transformation masks when it finds movement, with a fallback to another successful simulator.
`trial_with_entities` accepts supported schematic entities and preserves their motion and inventory.

Import preparation and trial jobs share a Rayon pool (all logical CPUs by default;
the CLI's `--jobs` overrides it). Database writes and file moves remain sequential.
Dryhb 1.15.2 and Dryhb 26.3 use a bounded number of reusable helper processes for parallel trials,
so their global state is never shared between simultaneous simulations. Single-worker
runs use the linked engine. Helpers and their private program directories are
cleaned up after the final simulation session releases them.

All Dryhb adapters include `ignore-anvil-damage.patch`: fmdb temporarily ignores
landing damage and anvil wear to measure movement. `build.rs` applies these patches
to private build-directory copies, preserving the pinned upstream sources.

## Upgrading

Never edit `upstream/` to fix an integration. Make changes in the adapter or Rust
wrapper. Run `python scripts/check_engines.py` to verify every source copy offline.

For Xcom, use `fmdb simulator update --ref <commit>`; it stages and regression-tests
the candidate before replacing the sources and lockfile.

For Dryhb, use `python scripts/vendor_engine.py dryhb-1.12.2 --ref <commit>`
(or `dryhb-26.3`). This downloads the pinned files to `.cache/engine-updates/`.
Review the staged sources and upstream release notes, replace `upstream/` and
`upstream.lock.json` together, and adjust the fmdb adapter if the API changed.
New upstream dependencies must be added to the manifest and staging script inputs.
Run `python scripts/check_engines.py`, `cargo test --workspace --locked` and
`cargo run --example engines_probe -- schemas/test_engine_2.schematic 600`.
Finally run `pnpm catalog:sync` and commit the regenerated database.

Adding an engine requires its source/adapter directory, build integration, one
Rust wrapper and one variant in the engine registry. Statistics and UI consume
the registry automatically.
