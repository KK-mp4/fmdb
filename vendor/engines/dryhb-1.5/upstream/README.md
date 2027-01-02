# MC1.5 / Core_tnt

C engine for Minecraft **1.5** server mechanics: pistons (before the 1.7 rewrite), rails, lever, TNT, falling blocks and
minecarts. Ported from `MC1.8/Core_tnt` and changed to follow the 1.5 server code.

> **Status (2027-01-02): working.** It matches the real 1.5 server code bit for bit on all test runs below [P' = tested
> against the game code, not proved]. Not checked in a live client. See [Validation](#validation).

## Quick start

From this folder (needs only `gcc`):

```bash
sh c/build.sh
```
```bash
c/umcases tests/scenarios/qc_update/start.txt tests/scenarios/qc_update/trigger.txt 3
```

`umcases start.txt trigger.txt maxTicks` loads the world of `start.txt` (no block updates), applies all the trigger lines at
tick 0, runs `maxTicks` game ticks and prints the state after every tick. Do not rebuild while `tests/wsim_check.py` is running:
it uses the same binary.

## Input: start file

One line each; `#` starts a comment. Coordinates are absolute, `y` from 0 to 255.

```
x y z <block> [property=value ...]
entity <type> x y z mx my mz [key=value ...]
```

The first line for a position wins. Blocks are placed silently: nothing updates, and a piston, rail or lever that should
react or pop does so only after it receives an update.

| block | properties (default first) |
|---|---|
| `air`, `sandstone`, `glass`, `redstone_block`, `obsidian`, `sand`, `tnt` | |
| `redstone_lamp`, `lit_redstone_lamp`, `double_wooden_slab`, `cobblestone_wall` | |
| `noteblock` | `note=0`..`24`, `powered=0\|1` |
| `piston`, `sticky_piston` | `facing=north\|south\|east\|west\|up\|down`, `extended=false\|true` |
| `piston_head` | `facing=`, `type=normal\|sticky` |
| `piston_extension` | `facing=`, `type=` (moving block without its tile entity; rarely needed) |
| `lever` | `facing=north\|south\|east\|west` (wall: the side the lever faces, away from its support), `up_z\|up_x` (floor), `down_x\|down_z` (ceiling); `powered=false\|true` |
| `anvil` | `facing=north\|south\|east\|west` |
| `wooden_slab` | `half=bottom\|top` |
| `fence_gate` | `facing=north\|south\|east\|west`, `open=false\|true` |
| `rail` | `shape=north_south\|east_west\|ascending_east\|ascending_west\|ascending_north\|ascending_south\|south_east\|south_west\|north_west\|north_east` |
| `golden_rail`, `activator_rail`, `detector_rail` | `shape=` (first six only), `powered=false\|true` |
| `leaves` | `check_decay=true\|false`, `decayable=true\|false` |

`slime` and `iron_trapdoor` are not here: they do not exist in 1.5. Any other name stops with exit code 3.

Entities: `falling_block` (`block=sand\|anvil`, `time=1`), `tnt` (`fuse=80`), `minecart`, `chest_minecart`, `hopper_minecart`,
`furnace_minecart`. `x y z` is the bottom centre of the box, `mx my mz` the velocity. Cart keys: `yaw=`, `reverse=0|1`;
furnace cart `fuel=`, `pushx=`, `pushz=`; hopper cart `enabled=1|0`; chest / hopper cart `slots=stone*3,,redstone*1`
(one entry per slot; items `stone dirt cobblestone redstone iron_ingot ender_pearl snowball egg bucket diamond_sword
iron_shovel saddle`).

## Input: trigger file

| line | effect (all at tick 0, in file order) |
|---|---|
| `poke x y z <block> [props]` | set the block like `/setblock` (`setBlockAndMetadataWithNotify`, flags 3) |
| `use x y z` | right-click a lever (no effect on any other block) |
| `pulse x y z` | place a redstone block, remove it after tick 1 |
| `update x y z` | send one neighbour update to that block |

## Output

```
T <tick>
B x y z id:meta [| tile entity]     non-air cells around the input, sorted by y, z, x (1.5 numeric ids)
L x y z <tile entity>               loaded tile entities, list order
K x y z blockId time priority       pending scheduled ticks
E <EntityClass> posX posY posZ motX motY motZ onGround fallDistance | ...
```

Entity numbers are raw IEEE bits: doubles as 16 hex digits, `fallDistance` as the decimal value of the float's bits. `posY` is
the box bottom plus half the height (so it differs from the `y` of the input line). Decode a double with Python:
`struct.unpack('>d', bytes.fromhex(h.zfill(16)))[0]`.

A last line `ABORT <code> at tick <t> <reason>` means the run stopped: **253** out of scope (TNT explosion, anvil damage,
hopper cart with two or more sources, update recursion over 4000), **254** capacity overflow. Blocks and entities printed for
earlier ticks are still valid. The process exit code is then 0, so check for `ABORT`.

## Limits

- World: a 96x96x96 box around the input. Capacities: 4096 pending ticks, 1024 block events, 256 entities, 65536 tile-entity
  records per run. Records are not reused, so a clock that moves pistons for many thousands of ticks overflows (254).
- Random ticks off, item drops ignored, all chunks loaded, no players, mobs or fluids. No redstone dust, torches, repeaters,
  comparators, buttons or observers.
- TNT ignition angle is random in the game; here it is 0 [H].

## Validation

Method: `oracle/WSim.java` runs the real 1.5 server code headless on the same input and prints the same trace; traces must be
byte-identical (runs that abort are compared up to the abort).

- Named scenarios (`tests/run_scenarios.py`): 11/11, with their expected lines.
- Random worlds, final engine: **9,150 worlds, 0 mismatches**: 1,400 each of plain, rail-heavy, floor and reduced-block-set
  worlds (30 ticks), 2,250 floor + entity worlds (40 ticks), 800 entity cubes and 500 heavy entity cubes (30 ticks).
  890 of the floor + entity worlds and 3 of the cube worlds stop early on an out-of-scope event (253) and are compared up to it.
- A further 1,200 worlds on the same engine, 0 mismatches: 200 each of plain, heavy, floor, floor + entity (used for the
  mutation checks), entity cubes and reduced block set; plus 200 `MOVING=1` worlds (pistons moving partial blocks into entities).
- Mutation checks (a bug planted on purpose must make some test differ): 17/17 caught. An 18th change (moving block placed with
  flags 2 instead of 4) cannot change server behaviour and is not counted.
- One real bug was found by the random worlds and fixed (detector rail popping while a piston placed it; scenario
  `popped_detector`). The 26.3 test cases in `ai/testing/cases` all use blocks or features that 1.5 does not have, so none ran.

If a result matters, check that exact case against the server: put it in `start.txt` / `trigger.txt` and compare

```bash
c/umcases start.txt trigger.txt 40 > c.txt
```
```bash
oracle/run.sh WSim start.txt trigger.txt 40 > java.txt
```
```bash
cmp c.txt java.txt
```

The oracle needs the remapped 1.5 server jar (`ai/Other_MC_version/mcp_map_1_5/server_mcp.jar`, git-ignored, built with
`oracle/Remap.java`) and the Java runtimes named in `oracle/run.sh`.

## Speed

Game ticks of one world per second, one thread, best of 3, i5-13420H with normal desktop load (load about 3, so expect noise).
Workloads from `tests/bench/gen.py`; run `python3 tests/bench/run.py`.

| workload | C 1.5 | C 1.8 | Java 1.5 | Java 1.5, lighting off |
|---|---:|---:|---:|---:|
| pistons (128 sticky pistons) | 69 000 | 55 000 | 180 | 6 700 |
| rails (256 powered rails) | 90 000 | 94 000 | 3 500 | 16 000 |
| carts (32 minecarts) | 88 000 | 65 000 | 36 000 | 26 000 |
| cube (dense random blocks, 24 cells poked every 8 ticks) | 2 160 000 | 1 850 000 | 2 200 | 115 000 |

- C 1.5 and Java final states are identical on all four, with lighting on and off. C 1.8 runs the same files but is another game version; its states are not compared.
- Java is the server code in the `oracle/` harness, not a full server. It computes skylight, the C engine does not; "lighting off" skips that.
- The Java runs are short (little JIT warm-up), the carts one especially: treat the Java numbers as rough.

## Layout

- `c/engine/umengine.h` block engine; `c/engine/ument.h` + `ument_types.h` entities; `c/engine/sintable.h` MathHelper sine table.
- `c/drv_cases.c` test-case driver.
- `oracle/` `WSim.java` (server harness), `Remap.java`, `Bench.java`.
- `tests/` `wsim_check.py` (random tests: `HEAVY=1`, `FLOOR=1`, `ENT=1`, `ENTS=1`, `MOVING=1`, `--m1`), `run_scenarios.py` +
  `scenarios/`, `bench/`.
- `SPEC.md` 1.5 mechanics notes and differences from 1.8.9. `@ref` comments in the C name the Java method each function follows.

Notable difference from the 1.8 engine: the rail + TNT piston layout **duplicates TNT** on 1.5 (`tests/scenarios/tnt_duper`).
