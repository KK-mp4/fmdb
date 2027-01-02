# MCB1.7.3 / Core_rails

C engine for **Minecraft Beta 1.7.3** (2026-12-19): pistons, sticky pistons, rails, powered rails, detector rails,
minecarts (empty, chest, furnace) and boats (on land), all with exact yaw, fences, glass, soul sand, sponge, trapdoors, stone slabs, wooden stairs, glowstone, stone, and a lever as the
only power source. Status: working: bit-exact against the real Beta 1.7.3 code on generated scenarios (headless `World`, not a live client). [P']

Source and ground truth:
- Beta had **no server jar**: singleplayer ran the whole `World` inside the client. Source = the client jar `ai/Other_MC_version/client_b1_7_3.jar`
  (sha1 43db9b49...), remapped to MCP names (RetroMCP b1.7 mappings) as `mcp_map_b173/client_mcp.jar`, decompiled to
  `ai/Other_MC_version/src_b173/net/minecraft/src` (git-ignored). Every `[Class:lines]` ref is checked there.
- Ground truth: the real classes run headless by `oracle/WSim.java` (a `World` subclass with an in-memory chunk provider). See `oracle/README_oracle.md`.

## Blocks (19 ids)
air, stone (1), sponge (19), glass (20), powered_rail (27), detector_rail (28), sticky_piston (29), piston (33), piston_head (34),
piston_extension (36, only produced by pistons), double_stone_slab (43), stone_slab (44, meta 0 = stone), wooden_stairs (53), rail (66), lever (69),
fence (85), soul_sand (88), glowstone (89), trapdoor (96). Metadata uses the Beta 4-bit values (`meta=N`).
Entities: `minecart`, `chest_minecart`, `furnace_minecart` (`EntityMinecart` types 0, 1, 2), `boat` (`EntityBoat`, on land: there is no water in the model).
**Not in Beta 1.7.3**: the **activator rail** (added in 1.5): dropped. The **lever** is an addition to the requested list: the only way to get power
(no redstone dust / torches / blocks in the set); it is the `pulse` trigger block.

## Input syntax (same trace format as `MC1.8/Core_tnt`)
`umcases start.txt trigger.txt maxTicks` (`sh c/build.sh` builds `c/umcases`).
- start.txt: `x y z <block> [meta=N]` (placed silently, no updates, first line wins; `piston_extension` cannot be placed) and
  `entity <minecart|chest_minecart|furnace_minecart|boat> x y z mx my mz [fuel=N pushx=D pushz=D seed=N]` (boat: `seed=` only). Keep `y` within 1..126.
- trigger.txt (run before the tick-0 dump): `poke x y z <block> [meta=N]` (`setBlockAndMetadataWithNotify`), `pulse x y z [meta=N]` (a **lever** with bit 8
  set, default `meta=5`, removed with `setBlockWithNotify(0)` after tick 1: the Beta short pulse), `use x y z` (`blockActivated`: lever / trapdoor),
  `update x y z` (`onNeighborBlockChange` from air), `noauto`.
- Trace per tick: `T t`; `B x y z name meta [| piston <stored> meta= dir= ext= head= prog=<float bits> last=<float bits> [noworld] [inv]]` (box = coordinates
  +-16, sorted y, z, x); `L` tile entities in `loadedTileEntityList` order; `K` scheduled ticks in set order; `E kind px py pz mx my mz` (doubles as raw hex
  bits) `onGround fallDistanceBits yaw=<rotationYaw float bits> <flip flag field_856_i> [| fuel= push=]`.

## Layout
- `c/engine/bengine.h`: block engine (world setters, recursive neighbour updates, power, scheduled ticks, tile entities, pistons, rails / `RailLogic`,
  other blocks, `clientTick`). `c/engine/bent.h`: AABB collision, `Entity.moveEntity`, minecarts, boats, rotation (`jatan2` = Java 8 `Math.atan2`),
  piston entity push, entity phase, entity lines. `c/drv_cases.c`: driver.
- `java_refs_map.json` / `java_refs.json`: every C function linked to Java lines (91) or documented C-only (30); `javarefs.py`: 0 unmapped.
- `oracle/`: `WSim.java` runs the real classes headless (`oracle/README_oracle.md`).
- `tests/wsim_check.py` (`random|rails|carts|lines|boats N SEED [ticks]`), `tests/run_scenarios.py` + `tests/scenarios/*` (9 named scenarios with
  expectations, checked on C and Java: `qc`, `short_pulse`, `rail_power_limit`, `detector_cart`, `furnace_push`, `double_slab`, `trapdoor_power`,
  `sponge_removal`, `boat_break`).
- `SPEC.md`: code-reading notes with refs (tick phases, setters, pistons, power, rails, blocks, minecarts, rotation, boats) and the **1.8.9 vs b1.7.3** table.

## Validation (2026-12-19) [P']
C and Java print the same trace (doubles / floats as raw hex bits); traces must be byte-identical. All on the final code:
- Random oracle scenarios, 0 differences: 3,400 (block cubes, rail floors, cart floors, rolling-cart lines) + 600 with minecart yaw in the trace
  + 600 boat floors + 800 regression runs after the boats. Java crashes (`RailLogic` `NullPointerException`) are all matched by `ABORT 253`.
- `jatan2` bit-identical to Java 8 `Math.atan2` on 400,196 inputs (incl. zeros, infinities, NaN).
- Named scenarios 9/9 on C and Java.
- Mutation checks, all detected: sponge range, detector delay, powered-rail brake, lever mobility, minecart flip +180, boat yaw clamp, boat break,
  boat push strength, detector rail seeing boats. Seeds and counts: `model.json` `validation`.

## How to re-check
    sh c/build.sh
    python3 tests/run_scenarios.py
    python3 tests/wsim_check.py boats 200 201 60      # also random | rails | carts | lines; runs are niced and memory-capped

## Out of scope (-> `ABORT 253`) and assumptions
- 253: `RailLogic` constructed on a cell that is no longer a rail (Java `NullPointerException`, e.g. a rail written over a lever whose removal pops it); tile entity
  access with `y` outside 0..127; a tile entity without world in `updateEntity`; update recursion deeper than 1500. 254: fixed box (96^3, margin 6) / capacity overflow.
- [H] Item drops are ignored (the oracle drops `EntityItem`s); `World.rand` is a zero source (nothing in the block set draws from it); no players, riders, mobs,
  water / fluids, random block ticks, lighting; all chunks exist; entities always tick; block `y` within 1..126.
- Boats are on land only (no water: they never float); the `posY < -64` boat kill is transcribed but not reachable in the box (unchecked).
- Pitch is always 0 (not traced). `Entity.rand` of minecarts and boats is a per-entity seeded `java.util.Random` (`seed=`), exact LCG.
- No power sources except the lever and the detector rail; no redstone dust, torches, repeaters, buttons, plates, TNT, sand.

## Main differences vs 1.8.9 (details: SPEC.md)
No block-event queue (pistons act inside the neighbour update, so a 1-tick pulse changes what is dropped); different tick order (entities, then block ticks);
linear 13-cell piston scan with raw moving-block writes, `func_31041_f` quasi-connectivity (y+2, sideways at y+1); no slime, no activator rail;
`Chunk.setBlockID` keeps old metadata during `onBlockRemoval`; sponge removal notifies 5x5x5 cells; minecart without speed cap, bugged cart-cart push; minecart yaw with a
180-degree flip flag; boats break only on a horizontal hit with > 0.15 speed left after the move, turn at most 20 degrees per tick.
