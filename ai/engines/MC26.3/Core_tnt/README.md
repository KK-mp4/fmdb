# MC26.3 / Core_tnt

C engine for Minecraft Java 26.3 piston machines: pistons, slime and honey, observers, note blocks, lamps, rails, falling
blocks, minecarts, TNT and the blocks around them. It runs the game's update, tick and block-event order on a fixed grid of
cells and can step entities (falling blocks, minecarts, primed TNT) with exact collision shapes. It stands alone: everything
it needs is in `c/`. Unverified in this repository.

**Assumptions:** random tick speed 0, no fluids (waterlogged is always false), all chunks loaded and entities always
ticking, no players, mobs or passengers. Every random value is taken as 0, and explosions are not modelled.

## Build and programs (`c/`)
`sh c/build.sh` builds three programs (build outputs, not sources):

| program | source | purpose |
|---|---|---|
| `umcases` | `drv_cases.c` | run one world from text files and print a per-tick trace (box 192^3) |
| `umpinhole` | `drv_pinhole.c` | brute-force driver for the pin-hole search family; prints one outcome byte per index (PGO build) |
| `umshapes` | `drv_shapes.c` | brute-force driver for 3D shape placements; box 30^3, world at most 16^3 |

Sources: `engine/umengine.h` (blocks, updates, ticks, pistons, rails), `engine/ument.h` (entities and Entity.move),
`engine/umvox.h` (exact VoxelShape / AABB port), `engine/blockshapes.h` (generated shape table), `engine/mthtables.h`
(generated Mth sin / asin / cos tables), `engine/umrun.h` (reset, repeat snapshots, outcome classification).
`umpinhole` and `umshapes` take positional arguments, printed by running them without any.

## Blocks
air, sandstone, glass, cyan_glazed_terracotta, redstone_block, slime_block, honey_block, observer, note_block, redstone_lamp,
iron_trapdoor, piston, sticky_piston, piston_head, moving_piston, sand, anvil, oak_slab, oak_fence_gate, cobblestone_wall, rail,
powered_rail, activator_rail, detector_rail, tnt, obsidian, dead_tube_coral_fan, oak_leaves.

| block | piston behaviour | notes |
|---|---|---|
| piston, sticky piston | push and pull, with block events and moving-piston block entities | follows the game's code; 0-tick pulses have no special case |
| slime, honey | sticky blocks that carry neighbours | |
| observer | | output on a change in front; 2 gt tick |
| note_block | | instruments harp, basedrum, hat, bass and snare only |
| redstone_lamp, iron_trapdoor | | |
| sand | PUSH_PULL, full-cube conductor | ticks in 2 gt; with air below it falls, which makes an entity |
| anvil | IMMOVEABLE | same falling rule |
| oak_slab | PUSH_PULL; only the double slab conducts | types bottom, top, double |
| oak_fence_gate | PUSH_PULL | opens with a signal; `in_wall` follows the walls beside it |
| cobblestone_wall | PUSH_PULL | side connections none / low / tall, post rule |
| rail, powered_rail, activator_rail, detector_rail | PUSH_PULL, no collision | connect to neighbours, pop without a rigid support below, power search along powered rails; detector rails answer to the real minecart search |
| tnt | PUSH_PULL, not a conductor | when placed or when a neighbour update finds a signal it primes a PrimedTnt at x+0.5, y, z+0.5 (fuse 80) and removes itself |
| obsidian | IMMOVEABLE | full block, inert |
| dead_tube_coral_fan | PUSH_PULL (pistons do not pop it) | no collision; becomes air when the block below stops being sturdy |
| oak_leaves | POPPED (pistons destroy it) | full block with an empty support shape; distance updates tick; no decay (random ticks off); drops ignored |

Collision and support shapes are exact per block state, including moving pistons.

### Entities
- Falling blocks (sand, anvil).
- Pistons pushing entities: collided entities, slime bounce, honey sticking, stuck entities, entities inside the piston base.
- Minecarts: empty, chest, hopper and furnace (old minecart behaviour), with rails, slowdown, cart-cart collision and pushing,
  hopper pulling and furnace push.
- Primed TNT: fuse, gravity, drag, Entity.move, piston pushes.

### TNT duplication
Moving a coral fan's support makes the fan break during the piston move. Its neighbour update primes a still-unmoved powered
TNT, but the piston still moves the TNT from the state it captured earlier, so one TNT primes and one arrives.

## Input for `umcases`
`umcases start.txt trigger.txt maxTicks`. (`umcases T start trigger maxTicks` is accepted as the same command.)
`umcases --classify start.txt trigger.txt tmax` prints one line `code gt`, the outcome of the manual run (codes below).

`start.txt`: one line per block, `x y z name key=value ...`. Booleans are `0` or `1`. The first line for a cell wins. Blocks
are placed silently, with no updates. Lines starting with `entity` are entities.

| block | keys |
|---|---|
| air, sandstone, glass, redstone_block, slime_block, honey_block, sand, tnt, obsidian, dead_tube_coral_fan | none |
| cyan_glazed_terracotta, anvil | `facing` |
| observer | `facing powered` |
| note_block | `instrument` (harp, basedrum, hat, bass, snare) `note powered` |
| redstone_lamp | `lit` |
| piston | `sticky facing extended` |
| piston_head | `sticky facing short` |
| iron_trapdoor | `facing half` (bottom or top) `open powered` |
| oak_slab | `type` (bottom, top, double) |
| oak_fence_gate | `facing open powered in_wall` |
| cobblestone_wall | `up north east south west` (sides none, low or tall) |
| rail | `shape` |
| powered_rail, activator_rail, detector_rail | `shape powered` |
| oak_leaves | `distance` (1 to 7) `persistent` |

`facing` is one of down, up, north, south, west, east. Rail `shape` is one of north_south, east_west, ascending_east,
ascending_west, ascending_north, ascending_south (powered rails only these six), plus south_east, south_west, north_west,
north_east for plain rails.

Entity lines:
```
entity falling_block x y z <block as in the block lines> vx vy vz
entity minecart|chest_minecart|hopper_minecart|furnace_minecart x y z vx vy vz [yrot=F] [flipped=0|1] [onground=0|1]
       [enabled=0|1] [fuel=N] [push=PX,PZ] [slots=ITEM*COUNT,ITEM*COUNT,,...]
entity primed_tnt x y z vx vy vz [fuse=N] [onground=0|1]          (fuse default 80)
```
- Each line is the state as after loading NBT. Hopper `enabled` defaults to 1; furnace `fuel` and `push` (push y = 0).
- Slots start at slot 0; an empty entry is an empty slot. Chest carts have 27 slots, hopper carts 5.
- ITEM: stone, dirt, cobblestone, redstone, iron_ingot (stack 64); ender_pearl, snowball, egg, bucket (16); diamond_sword,
  iron_shovel, saddle (1). Only identity and stack size matter. No loot tables, no passengers.

`trigger.txt`, one per line:
- `poke x y z name key=value ...`: set a block with flags 3 (updates).
- `pulse x y z`: place a redstone block, removed again after the first tick.
- `fire x y z`: schedule an observer tick in 2 gt.
- `update x y z`: a block update at that position.
- `noauto`: skip the automatic per-observer runs.
- `#` starts a comment.

Runs: one `manual` run for the listed triggers (skipped when there are none and the world has observers), then one run per
observer that fires only that observer, unless `noauto`.

## Output of `umcases`
Per run, a line `RUN <label>` followed by one JSON line per tick (tick 0 is the start state):
`{"t":N,"oos":null|"abort-oos"|"abort-box","blocks":[[x,y,z,"state"],...],"log":[...],"entities":[...]}`.
`entities` appears only when there are entities:
- falling block `[id,"falling_block",x,y,z,block,vx,vy,vz,time,onGround,fallDistance]`
- minecart `[id,type,x,y,z,vx,vy,vz,onGround,fallDistance,yRot,flipped,{fuel,push | enabled | signal,slots}]`
- primed TNT `[id,"primed_tnt",x,y,z,vx,vy,vz,onGround,fallDistance,fuse]`

Doubles are printed with `%.17g`. A run that cannot continue prints its last complete tick with `abort-oos` or `abort-box`.

## Outcome codes (`--classify`, `umpinhole`, `umshapes`)
0..239 dead after that many gt, 240 dead after 240 or more, 249 left the world (`umshapes`), 250 flying (state repeats
shifted), 251 loop in place, 252 undecided at the tick limit, 253 out of scope, 254 C box or capacity overflow.

## Limits
- **253 (out of scope):**
  - a primed TNT reaches fuse 0 (the explosion is not modelled);
  - an anvil lands with `ceil(fallDistance - 1) >= 1` (its damage roll uses an unseeded random);
  - a hopper minecart has 2 or more container minecarts in its pull box (random choice; exactly one is handled).
- **254 (box or capacity):** a block write comes within 6 cells of the grid edge; an entity leaves the box's inner region; more
  than 128 entities; collision-list or VoxelShape overflow. The world is a fixed grid that does not scroll, and there are no
  world height limits, so world-bottom checks are replaced by this.
- **Not modelled:** the new minecart behaviour, passengers and rider input, fluids, damage and drops, furnace fuel adding, loot
  tables, item entities (dropped items are ignored), comparator output, and any random number generation (all values are 0).
