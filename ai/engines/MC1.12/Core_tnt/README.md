# MC1.12 / Core_tnt

C engine for Minecraft 1.12.2: pistons, observers, rails, TNT, falling blocks and minecarts. It is a transcription of the
1.12.2 code and has its own rules (recursive neighbour updates, no shape updates, tile-entity piston progress 0.5 per gt),
so it is not derived from the 26.3 engines.

## Blocks
air, sandstone, glass, cyan_glazed_terracotta (push only), redstone_block, slime, observer, noteblock (tile entity),
redstone_lamp / lit_redstone_lamp, piston / sticky_piston / piston_head / piston_extension, iron_trapdoor, obsidian, sand, anvil,
wooden_slab / double_wooden_slab (oak), fence_gate (oak), cobblestone_wall, rail, golden_rail, activator_rail, detector_rail,
tnt, leaves (oak). Honey and coral do not exist in 1.12.

## Files (`c/`)
- `engine/umengine.h`: blocks, world and tile-entity logic, pistons, observers, rails.
- `engine/ument.h`, `engine/ument_types.h`: entities (collision, falling blocks, primed TNT, minecarts, pistons moving entities).
- `engine/boxes12.h`: generated collision boxes of all 233 states and the MathHelper tables.
- `drv_cases.c` -> `umcases start.txt trigger.txt maxTicks`. `sh c/build.sh` builds it (default box 96^3; override with
  `-DBX= -DBY= -DBZ=`).

## Input (start.txt)
```
x y z <1.12 block id> [prop=value ...]        e.g. 0 101 0 sticky_piston facing=up / 2 101 0 golden_rail shape=east_west
x y z noteblock note=N powered=0|1
entity falling_block x y z vx vy vz [block=sand|anvil] [time=N]
entity tnt x y z vx vy vz [fuse=N]
entity minecart|chest_minecart|hopper_minecart|furnace_minecart x y z vx vy vz [yaw=F] [reverse=0|1] [fuel=N pushx=X pushz=Z]
       [enabled=0|1] [slots=ITEM*N,,ITEM*N...]  (items: stone dirt cobblestone redstone iron_ingot ender_pearl snowball egg bucket
       diamond_sword iron_shovel saddle)
```
Blocks are placed silently (no updates); the first line for a cell wins. Keep y in 0..255.

Triggers (trigger.txt): `poke x y z <block> [props]` (setBlockState, flags 3), `pulse x y z` (redstone block, removed after
the first tick), `fire x y z` (observer tick in 2 gt), `update x y z` (neighbour update from air), `noauto`.

## Trace (stdout)
One block of lines per tick: `T t`; `B x y z state [| TE]` for the input bounds +-16, sorted (y, z, x); `L` tickable tile
entities; `K x y z block time prio` pending ticks (time is absolute world time); `E` entities (positions and motion as raw
double bits). A run that cannot continue prints `ABORT <code> at tick N`.

## Limits
- 253 (out of scope): a primed TNT reaches fuse 0 (explosion); an anvil lands with `ceil(fallDistance - 1) > 0` (damage roll);
  a hopper minecart finds 2 or more source inventories; update recursion deeper than 4,000.
- 254: a C box or capacity overflow. The world is a fixed grid that does not scroll.
- Assumed setup: entities always tick, all chunks loaded, randomTickSpeed 0, tile and entity drops off, TNT ignition angle 0.
- Not modelled: players, mobs, passengers, item entities, fluids, explosions, comparators.

## TNT duplication
A moved golden, activator or detector rail breaks during the piston move and sends immediate neighbour updates; a powered TNT
next to it that has not been moved yet primes, and its state was already captured, so it also arrives at the destination.
