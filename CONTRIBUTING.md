# Contributing to Flying Machine DB

FMDB uses GitFlow. Fork the repository, branch from upstream `develop`, and open your pull request against `KK-mp4/fmdb:develop`. Keep the PR focused and describe what changed and how you checked it. Link any related issue or open problem.

## Local setup

Install the pinned [Rust toolchain](rust-toolchain.toml), a C++17 toolchain (Visual Studio C++ Build Tools and LLVM/Clang on Windows), Node.js 24+, pnpm 11.20.0, and Python 3. Run commands from the repository root.

```sh
pnpm install --frozen-lockfile
pnpm exec playwright install chromium
pnpm assets
```

## Add a flying machine

1. Put the `.schematic`, `.schem`, or `.litematic` file in `catalog/!queue/`. The importer moves it and its sidecar into `catalog/<version>/<directions>/` and assigns an `FM-` ID.
2. Add a matching JSON sidecar such as `my-engine.json` for `my-engine.litematic`. Include known designer credits (for example, `"designers": [{"dc_username": "skyepk"}]`), the original `source_url`, and a `creation_date` with a timezone. Add an optional `description` string of up to 140 characters to display it on the machine page.
3. If the machine needs a specific startup, set `starting_sequence` in the sidecar. Use one array of steps per trial. Each step uses an absolute game `tick`, an `action` of `update` or `power`, and a `pos` of `[x, y, z]` relative to the minimum occupied corner. For `power`, include `duration` in game ticks (`0` gives a zero-tick pulse). The machine must keep moving after the startup ends.
4. Import and verify the catalog.

   ```sh
   cargo run --locked -p fmdb-native -- import catalog
   cargo run --locked -p fmdb-native -- verify catalog
   ```

5. Commit the organized schematic, its sidecar if present, and `data/fmdb.sqlite3`. Push your branch and open a PR to `develop`. Include the Minecraft Java Edition version you tested and any special startup steps.

Use `cargo run --locked -p fmdb-native -- sync catalog` after intentionally removing a source. If the generated database conflicts with `develop`, regenerate it from the current `develop` database with both sets of catalog changes. Use `--jobs 4` to limit CPU and memory use during import or verification.

Import saves the fastest successful startup for each movement mode. An automatically discovered startup uses `{"tick":0,"action":"activate","pos":[x,y,z],"pulse":false}` for a block update or `"pulse":true` for the simulator's built-in piston pulse. The importer replays these starts while trying removals, stone and glass substitutions, and sideways piston rotations. Each trial gets up to one extra cycle beyond the original proof tick, capped by `--max-ticks`. The final variant replays with the full tick budget and retains every original movement vector and cycle period in the source orientation. Set `"optimize": false` in the sidecar to keep the original layout and its saved startup instructions. Manually measured and reimport-locked records follow their existing import rules.

Run `fmdb analyze <source>` to inspect the startup and optimization results. Run `fmdb export <id> --optimized --mc-version 1.20.4 --format litematic --output optimized.litematic` to export the improved variant and print its rebased startup coordinates.

The website shows and exports the optimized build when one is available. The **Download original file** link serves the submitted schematic. When import reports an optimized machine with multiple flight directions, download its optimized export and test stopping and turning during flight in Minecraft.

## Submit a Lean proof

Pick a problem from [Open Problems](web/open-problems/) and follow [the Lean instructions](web/join.txt). Work in `ai/lean` with the upstream project's pinned Lean toolchain and run `lake build UM.Speed.Final` and a build of your changed module. Open the PR in [Dryhb's Lean MineCraft Model repository](https://github.com/Dryhb/Lean-MineCraft-Model/pulls). Include the FMDB problem ID and URL, theorem names and hypotheses, model version, and build results.

## Update a simulation engine

- **Xcom** uses `cargo run --locked -p fmdb-native -- simulator update --ref <commit>`. The command tests the candidate before replacing the pinned copy.
- **Dryhb** uses `python scripts/vendor_engine.py <engine> --ref <commit>`, with the engine ID from `vendor/engines/`. Review `.cache/engine-updates/<engine>/`, then replace the vendored `upstream/` and `upstream.lock.json` together. Put integration fixes in the adapter or Rust wrapper. [Engine layout and upgrade details](vendor/engines/README.md#upgrading)

```sh
python scripts/check_engines.py
cargo test --workspace --locked
cargo run --locked --example engines_probe -- schemas/test_engine_2.schematic 600
pnpm catalog:sync
cargo run --locked -p fmdb-native -- verify catalog
```

Commit the vendored changes and refreshed `data/fmdb.sqlite3` in the same PR. Machines with `reimport_locked = 1` keep their archived movement proofs and published stats. Unlock a machine before replacing those proofs or changing its `starting_sequence`.

## Update Java Edition compatibility

Add public releases and hotfixes in version order to [the release registry](crates/fmdb-core/src/mcje-releases.tsv). Use the official release date, and keep existing release IDs when inserting an older release. The rows before Beta 1.5 record block history for the registry. [Java Edition version history](https://minecraft.wiki/w/Java_Edition_version_history)

Add new simulator blocks to [the block registry](crates/fmdb-native/src/mcje-blocks.tsv). The optional third column gives the first release with the modeled behavior when it differs from the first release with the block. Each simulator model's `game_version_id` references a release. Run `pnpm catalog:sync` to refresh SQLite and the local site. Locked records get timeline measurements from their saved build.

## Website and archive changes

- For local web development, install `wasm-pack` 0.13.1, then run `pnpm build:wasm`, `pnpm catalog:sync`, and `pnpm dev`. For web PRs, run `pnpm build`, `pnpm exec tsc --noEmit`, and `pnpm test:browser`. [CI workflow](.github/workflows/ci.yml)
- For a new open problem, add `web/open-problems/<id>.md` with a title and `## Goal`. Add the same numeric ID to `open_problems` in SQLite with `solved = 0` and a difficulty from 0 to 100.
- For timeline milestones, add a row to `timeline_events` with the title, UTC Unix timestamp, and date precision (`day`, `minute`, or `second`). Use SQLite 3.45+ when editing the database directly, commit `data/fmdb.sqlite3`, and refresh local site data with `cargo run --locked -p fmdb-native -- build-site --out .cache/site`.
