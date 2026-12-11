# MC1.15 / Core_tnt

Port of `MC26.3/Core_tnt` to Minecraft **1.15.2** (2026-12-10 to 2026-12-11). Block engine `c/engine/umengine.h`, entity engine
`c/engine/ument.h`, VoxelShape machinery `c/engine/umvox.h`; all follow the vanilla 1.15.2 server code directly (no Lean model).
Status: checked bit-exactly against the real 1.15.2 server code on headless scenarios, not in a live client.

Source and ground truth:
- Source: `ai/Other_MC_version/src_1_15/net/minecraft` (decompiled 1.15.2 server, Mojang names, `mappings_1_15`). Every
  `[Class:lines]` reference points there (`javarefs.py`: 0 unmapped, 0 errors, 0 unresolved).
- Ground truth: the vanilla 1.15.2 `server.jar` remapped to Mojang names (`ai/engines/MC1.15/PREP.md`), run headless by
  `oracle/WSim.java` (details: `oracle/README_oracle.md`). Game jars, mappings and build outputs are git-ignored.

## Blocks (28)
Same set as 26.3: air, sandstone, glass, cyan_glazed_terracotta, redstone_block, slime_block, honey_block, observer, note_block,
redstone_lamp, iron_trapdoor, piston, sticky_piston, piston_head, moving_piston, sand, anvil, oak_slab, oak_fence_gate,
cobblestone_wall, rail, powered_rail, activator_rail, detector_rail, tnt, obsidian, dead_tube_coral_fan, oak_leaves.

## Layout
- `c/engine/umengine.h` blocks / world, `ument.h` entities, `umvox.h` VoxelShapes, `umrun.h` run layer.
- `c/engine/blockshapes115.h`, `mthtables115.h`: GENERATED from the 1.15.2 jar (`oracle/run.sh DumpShapes ...`, `DumpMth ...`).
- `c/drv_cases.c` → `c/umcases start.txt trigger.txt maxTicks` (also `umpinhole`, `umshapes`). Build: `sh c/build.sh`.
- `oracle/`: `run.sh <Class> [args]`, `WSim.java` (full-world oracle), `CollideCheck.java` (shape oracle), `DumpShapes.java`,
  `DumpMth.java`, `Boot.java`, `shadow/` (headless `ServerChunkCache`).
- `tests/wsim_check.py`: C vs Java, `cases 40` or `random N SEED TICKS` with env `PISTON` / `FLOOR` / `HEAVY` / `ENTS`
  (`ORACLE_ONLY=1`: Java alone; `KEEP=1`: keep files; `UMC=`: other C binary). `tests/one_ents.py SEED:IDX`: re-run single ENTS runs.
- `tests/vox_check.sh [N] [SEED]`: umvox.h vs the real shape classes. `tests/run_scenarios.py`: named scenarios.
- `SPEC_diff_world.md`, `SPEC_diff_entities.md`: 26.3 → 1.15 reading notes written before the port [H]; the oracle decides.
- Run oracle batches with `nice -n 19`, one JVM at a time, ≤ 200 scenarios per run (big batches slow the machine).

## Validation (2026-12-11) [P' oracle]
- `ai/testing/cases`: 46/46, 0 differences.
- Random block worlds: 200 default, 200 `PISTON`, 200 `FLOOR` (30 gt), 200 `HEAVY` (40 gt): 0 differences (earlier block runs: 5,000, 0).
- Random entity worlds (`ENTS`, 60 gt, seeds 101-103): 600, 0 differences; 295 stop at an out-of-scope 253 event (mostly TNT
  explosions) and are compared up to that tick.
- `vox_check.sh`: 2 × 200,800 query lines (seeds 1, 2), 0 differences.
- Named scenarios, 6/6 on C and Java: `qc`, `qc_update`, `short_pulse` (1-gt pulse drops the block), `slime_machine`,
  `honey_slime` (honey and slime do not stick), `tnt_duper` (the 1.12 layout does NOT duplicate: the TNT block is only pushed).
- Mutation checks (one 26.3 behaviour put back each time), all caught: moving head `SHORT = extending` (vox, 448 lines), 26.3
  `findBits` (vox, 12 lines), moveBlocks update-state order (ENTS 7:80), falling-block spawn without `(1 - 0.98F) / 2` (sand drop),
  unsigned-z entity order (ENTS 104:30), no world-border shape (ENTS 105:117). The last four were NOT caught by 100 random ENTS runs:
  these mechanics are rare in the generators [P'].

## Main differences 26.3 → 1.15.2 (all oracle-confirmed)
- **World:** no `CollectingNeighborUpdater`: `updateNeighborsAt` / shape updates run directly and recursively (order W E D U N S);
  setBlock calls `onRemove` for every change; 1.15 block-entity lists (`tickableBlockEntities`, pending list); walls have boolean
  sides; `isFaceSturdy` uses the occlusion shape (no leaves exclusion).
- **Pistons:** moving placements use flags 68; in `moveBlocks` the state array is filled with `--j` but read with `j++` from 0, so
  neighbour updates use the states in reverse order [PistonBaseBlock:293-397]; moving head `SHORT = !extending`
  [PistonMovingBlockEntity:341-373]; entity push box: head default state, union with the unit cube, stuck box `1.5000000999999998`.
- **Shapes:** `DiscreteVoxelShape.forAllBoxes` walks x outer / y inner and merges −x/+x then −y/+y (used by `toAabbs` and
  `optimize`); the 1.15 `IndirectMerger` keeps outside points whenever the op allows; `findBits` uses `floor` and a fixed 1e-7;
  `Shapes.create` has no thin-box check. These decide grid points and so where `collide` stops an entity.
- **Entities:** `Entity.move` via `bb.move` + `setLocationFromBoundingbox`; the world-border shape sits in the collision list after
  the entity shapes (inside the border it only turns a move with |d| < 1e-7 into 0); an entity changes chunk list only in
  `updateChunkPos` after its own tick, and queries walk chunk x, chunk z (signed), section y, then list order; falling blocks
  spawn at `y + (1 - 0.98F) / 2`; minecart logic in `AbstractMinecart` (no `OldMinecartBehavior`); float `Mth.sin/cos` tables.

## Out of scope (253 / 254) and [H]
- 253: TNT explosion, anvil damage roll, hopper minecart with ≥ 2 sources (random), setBlock nesting > 3000.
- 254: C box or fixed capacity overflow (see `model.json` limits).
- [H] every level random draw is 0 (oracle `ZeroRandom`); world-border shape is a far-away stand-in (exact inside the C box).
- [H] Assumed setup: all chunks loaded and entity-ticking, `randomTickSpeed 0`, no drops, no players / mobs / fluids.
