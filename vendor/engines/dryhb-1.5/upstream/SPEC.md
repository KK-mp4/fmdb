# MC1.5/Core_tnt: specification notes (1.5 code reading, checked against the server code)

Source: `ai/Other_MC_version/src_1_5/net/minecraft/src` (the 1.5 server jar remapped with MCP 7.42 and decompiled; git-ignored).
Ground truth: the same remapped jar run headless by `oracle/WSim.java`. Method-level Java references are in the `@ref` comments.

## World
- Blocks are `id` + 4-bit metadata. `World.setBlockAndMetadataWithNotify` calls `Chunk.setBlockIDWithMetadata`, which first
  writes the new id with the OLD metadata, calls `breakBlock` of the old block (also when the id does not change), then writes
  the metadata, calls `onBlockAdded` and creates a tile entity if needed. `setBlockMetadataWithNotify` calls neither
  `breakBlock` nor `onBlockAdded`.
- A neighbour update carries a block id only (no source position). Order: W E D U N S.
- Scheduled ticks: at most 1000 per game tick, ordered by (time, priority, insertion).
- Block events: two buffers, drained until empty, after the scheduled ticks.
- Tile entities: one list, `loadedTileEntityList`, with no separate "tickable" list.

## Pistons (before the 1.7 structure helper)
- `canExtend` / `tryExtend`: one straight column, at most 12 blocks. The move loop starts at the far end and reads each cell when
  it reaches it. No slime, no side branches.
- Event 0 (extend) and event 1 (retract) take the direction from the event parameter. A retracting piston has its metadata set
  without the extended bit as soon as the event is queued.
- `TileEntityPiston.updateEntity`: progress += 0.5 per tick; at the end it pushes entities once more (1.0, 0.25). While
  extending it pushes with `progress - lastProgress + 1/16`.

## Rails, redstone, other blocks
- Powered and activator rails search up to 8 further rails. Detector rail cart search box is shrunk by 0.125.
- Redstone lamp: 4-tick turn-off delay. Fence gate: metadata bit 4 = open (no "powered" bit). Leaves: `breakBlock` sets the
  check-decay bit in the 3x3x3 neighbourhood (decay itself needs random ticks, which are off).
- Wall connects to walls, fence gates and opaque full cubes.

## Lever
- Metadata 0..7 = orientation, bit 8 = powered. Weak power 15 to every side, strong power 15 into the block it hangs on.
- Toggling (`use`) writes the metadata (flags 3), then notifies the lever's neighbours and its support's neighbours.
- It pops off when no neighbour can hold it or its own support is gone; pistons destroy it (`Material.circuits`).
- A falling anvil may replace it.

## TNT duplication
On 1.5 the rail + TNT piston layout duplicates TNT (`tests/scenarios/tnt_duper`); on the 1.8.9 model it does not.

## Entities
- `posY` is the entity's centre-like point: box bottom = `posY - yOffset`, with `yOffset` = half the height (falling block,
  primed TNT, minecarts). Entity lines of a start file give the box bottom.
- `AxisAlignedBB` is never re-sorted into min <= max.
- Collision boxes are computed from the Block classes on every query. The one shared state that survives between queries is the
  wooden slab's `Block` bounds (a piston-carried slab uses what the last query left).
- `moveEntity` resolves Y, then X, then Z; there is no block-landing hook.
- Falling block: spawned at the cell centre; removes its block after the first move; drag 0.98 before the ground test; lands only
  if the cell below it is not air.
- Primed TNT: `fuse-- <= 0` explodes (out of scope here). Its ignition angle is random in the game and fixed to 0 here [H].
- Minecarts: rail height `y + 0.5`; speed clamp 0.4 for every type; yaw from `Math.atan2` (ported from fdlibm); powered rail
  boost / brake; furnace push added with factor 0.05 after drag 0.8; chest and hopper drag depends on fill; the hopper minecart
  takes from an inventory in the block box above it.

## Out of scope (the run stops with 253)
Primed TNT explosion, anvil damage roll, hopper minecart with two or more source inventories. Capacity overflow: 254.

## Main differences 1.8.9 -> 1.5
| topic | 1.8.9 | 1.5 |
|---|---|---|
| blocks | slime, iron trapdoor | neither exists |
| rail + TNT piston duper | no duplicate | duplicates |
| piston move | structure helper (branches with slime) | one column, `canExtend` / `tryExtend` |
| block states | `IBlockState` | id + metadata |
| tile-entity lists | loaded + tickable | loaded only |
| entity `posY` | box bottom | box bottom + `yOffset` |
| AABB | sorted in the constructor | stored as given |
| collision boxes | mutable `Block.minX..maxZ` of several blocks | computed per query; only the slab bounds matter |
| falling block removes its source | before moving | after the first move |
| cart rail height | `y + 1/16` | `y + 1/2` |
| furnace cart push factor | 1.0 | 0.05 |
