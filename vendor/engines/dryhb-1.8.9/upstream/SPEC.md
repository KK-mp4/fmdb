# MC1.8/Core_tnt: specification notes (1.8.9 code reading, oracle-verified)

Source: `ai/Other_MC_version/src_1_8/net/minecraft` (decompiled `server_1_8_9.jar` remapped to MCP names; every `[Class:lines]` ref
cites these files). Ground truth for checks: the vanilla `server_1_8_9.jar` through `oracle/WSim.java`.

## Name map (1.12 -> 1.8.9 MCP)
| 1.12 | 1.8.9 |
|---|---|
| `World.neighborChanged` | `World.notifyBlockOfStateChange` [World:404-434] -> `Block.onNeighborBlockChange` |
| `World.notifyNeighborsOfStateChange(pos, blk, obs)` | `World.notifyNeighborsOfStateChange(pos, blk)` [World:369-376] (no observer pass) |
| `EnumPushReaction` (`getMobilityFlag`) | `Material.getMaterialMobility` (`0` normal, `1` destroy, `2` block) [Material:108-120] + `Block.getMobilityFlag` [Block:724-726] |
| `Block.isTopSolid` / `BlockFaceShape` | `World.doesBlockHaveSolidTopSurface` [World:1830-1844] (no `BlockFaceShape` in 1.8) |
| `IBlockState.addCollisionBoxToList` | `Block.addCollisionBoxesToList` [Block:300-305] -> `Block.getCollisionBoundingBox` [Block:307-316] (reads mutable `Block.minX..maxZ` [Block:102-107]) |
| `Entity.move(MoverType, x, y, z)` | `Entity.moveEntity(x, y, z)` [Entity:351-672] (no `MoverType`, no `0.51` piston clamp) |
| `TileEntityPiston.moveCollidedEntities` | `TileEntityPiston.launchWithSlimeBlock(v1, v2)` [TileEntityPiston:58-96] |
| `World.spawnEntity` | `World.spawnEntityInWorld` [World:869-891] |

## Tick phases
`MinecraftServer.updateTimeLightAndEntities` [MinecraftServer:545-613] calls `WorldServer.tick()` [WorldServer:156-202] then
`WorldServer.updateEntities()` [WorldServer:443-453]:
1. `worldTotalTime + 1` [WorldServer:184].
2. `tickUpdates(false)` [WorldServer:190, 460-519]: moves due `NextTickListEntry` items (cap **1,000** per tick [470], ordered by
   `(scheduledTime, priority, tickEntryID)` [NextTickListEntry:44-56]) to `pendingTickListEntriesThisTick`, then calls `updateTick`
   if the block at `pos` is non-air and still matches `entry.getBlock()` [500-510].
3. `updateBlocks` [WorldServer:192]: random ticks skipped (`randomTickSpeed 0` assumed).
4. `sendQueuedBlockEvents` [WorldServer:201, 860-887]: double-buffered `blockEventQueue[2]`; swaps `blockEventCacheIndex` each pass
   until empty; `addBlockEvent` [848-858] dedupes `(pos, id, param, block)` against the current buffer.
5. `World.updateEntities` [World:1148-1291]:
   - Entities [1148-1231, 1319-1398]: iterates `loadedEntityList` by index (entities spawned during the phase tick in the same tick;
     dead ones removed in place); chunk relocation (`Chunk.addEntity` clamps `y` section to `0..15` [Chunk:620-655]).
     `WorldServer.updateEntities` stops after **1,200** gt without players [WorldServer:444-448]; "always ticking" assumed [H]
     (oracle calls `resetUpdateEntityTick()`).
   - Tile entities [1233-1288]: sets `processingLoadedTiles = true`, iterates `tickableTileEntities` (`ITickable` = only
     `TileEntityPiston`), removes invalidated TEs from `tickableTileEntities`, `loadedTileEntityList` and the chunk map; clears
     `processingLoadedTiles` and flushes `addedTileEntityList`.

## `setBlockState` and power [World:257-297, 369-434, 2457-2514; Chunk:461-555]
- `Chunk.setBlockState`: state identity (`old == new`) returns `null` (no-op) [472]; writes cell [491]; if `oldBlock != newBlock`
  calls `oldBlock.breakBlock` [492-498]; aborts if cell block no longer matches `newBlock` [500-504]; if `oldBlock != newBlock` calls
  `newBlock.onBlockAdded` [536-538]; creates TE for `ITileEntityProvider` if missing (`BlockNote` creates `TileEntityNote`;
  `BlockPistonMoving.createNewTileEntity` returns `null` [BlockPistonMoving:35-37]).
- `World.setBlockState`: if `flags & 1`, calls `notifyNeighborsOfStateChange(pos, oldBlock)` in `W E D U N S` order [World:285-290,
  369-376]. No flag 16 and no observer pass exist in 1.8.9.
- Power: `isNormalCube` = `blockMaterial.isOpaque() && isFullCube() && !canProvidePower()` [Block:232-234]; `getRedstonePower` =
  `isNormalCube ? getStrongPower(pos) : getWeakPower(pos, face)` [World:2492-2498]; `getStrongPower` and `isBlockPowered` scan
  `D U N S W E` (`EnumFacing.values()`), stopping early at `15` / `> 0` [World:2457-2514]. Only `redstone_block` (weak 15
  [BlockCompressedPowered:21-23]) and powered `detector_rail` (weak 15, strong 15 to `UP` [BlockRailDetector:75-86]) provide power in
  the model's 26-block set.

## Pistons [BlockPistonBase:63-400; BlockPistonStructureHelper:33-171; TileEntityPiston:58-131; BlockPistonMoving:44-210]
- `shouldBeExtended` [BlockPistonBase:89-111]: 6 faces except `facing`, own `DOWN`, then `pos.up()` 5 faces except `DOWN` (QC).
- `checkForMove` [76-87]: extend checks `canMove` then queues event `(0, facing)`; retract **immediately sets `EXTENDED=false` with
  flags 2** [84] before queuing event `(1, facing)`.
- `onBlockEventReceived` [114-199]: re-checks `shouldBeExtended` (powered on retract -> restores `EXTENDED=true` flags 2 and aborts
  [120-121]; unpowered on extend -> aborts [122-123]). Event 0: `doMove(..., true)` then `setBlockState(EXTENDED=true, flags 2)` [133].
  Event 1: clears front piston TE if present, replaces base with `piston_extension` (flags 3) + retracting TE (`pistonState` from
  `getStateFromMeta(param)`, `source = true` [148-158]); sticky pulls from `pos + 2*facing` (or cancels an extending same-facing
  `piston_extension` there [161-178]); normal clears `pos + facing` with `setBlockToAir`.
- `canPush` [278-317]: `obsidian` false; `y` in `0..255` and not pushing beyond `0`/`255`; non-pistons: `piston_extension` false
  (hardness `-1`), mobility `BLOCK` (`anvil`, `piston_head`) false, mobility `DESTROY` (`leaves`) -> `destroy` flag; extended pistons
  false; any `hasTileEntity` block (`noteblock`) false. `BlockRailBase.getMobilityFlag` overrides `Material.circuits` to `NORMAL` (`0`)
  [BlockRailBase:134-136].
- `doMove` [319-400]: retract clears `pos + dir` with `setBlockToAir` first [320-322]; runs `BlockPistonStructureHelper` (slime
  branching, push limit 12). Destroys `toDestroy` in reverse with `setBlockToAir` (flags 3) [337-345]. Moves `toMove` in reverse
  [347-361]: **reads `getBlockState(pos)` inside the loop** [349], calls `setBlockToAir(pos)` (flags 3, immediate neighbour updates!)
  [352], places `piston_extension` (default `TYPE=normal`, `FACING=dir`, flags 4) + TE holding the **raw** state (`source = false`)
  [354-358]. Extending places `piston_extension` at `pos + dir` (flags 4) + head TE (`source = false` [378]). Post-loop notifications
  notify destroyed, moved, and (when extending) both `headPos` (`piston_head`) and `pistonPos` (`this`) [382-397]. Because `getBlockState`
  is read after earlier reverse-loop `setBlockToAir` notifications, a moved powered rail that primes an adjacent powered TNT turns that
  cell to air before it is read — so the 1.12 rail-notify TNT duper does not duplicate in 1.8.9 (`tests/scenarios/tnt_duper`).
- `TileEntityPiston.update` [111-131]: `lastProgress = progress`; if `lastProgress >= 1.0F`, calls `launchWithSlimeBlock(1.0F, 0.25F)`,
  removes and invalidates TE, places `pistonState` (flags 3) and notifies `pos`; else `progress = min(1.0F, progress + 0.5F)` and,
  **only when `extending`**, calls `launchWithSlimeBlock(progress, progress - lastProgress + 0.0625F)`.

## Other blocks
- **Rails** [BlockRailBase:81-534; BlockRail:19-24; BlockRailPowered:32-163; BlockRailDetector:55-171]: support is
  `World.doesBlockHaveSolidTopSurface` [World:1830-1844] (opaque full cubes and `wooden_slab half=top`; pistons and piston heads have
  `isFullCube() == false` and are **not** top-solid); unsupported rails pop via `setBlockToAir` [BlockRailBase:114-117]; powered and
  activator rails search up to 8 rails; `BlockRailDetector.updatePoweredState` [88-115] toggles `POWERED` (flags 3), notifies `pos`
  and `pos.down()`, and schedules a 20-gt tick when a cart is present (no `updateConnectedRails` call in 1.8).
- **Iron trapdoor** [BlockTrapDoor:115-132, 187-192]: pops unless attached to `isValidSupportBlock` (opaque full cube or any slab in
  this block set); toggles `OPEN` (flags 2) gated by `pw || blk.canProvidePower()`.
- **Fence gate** [BlockFenceGate:134-149]: power check gated by `pw || blk.canProvidePower()`, writes `OPEN` / `POWERED` (flags 2).
- **Cobblestone wall** [BlockWall:112-123, 141-147]: world stores raw state; `canConnectTo` connects to walls, fence gates, and opaque
  full cubes (used for collision boxes).
- **Leaves** [BlockLeaves:29-60]: `breakBlock` sets `CHECK_DECAY=true` (flags 4) in the `3×3×3` neighbourhood; decay requires random ticks.
- **Note block / lamps / TNT / falling blocks**: `TileEntityNote` stores `note` and `previousRedstoneState` [BlockNote:26-54];
  `redstone_lamp` / `lit_redstone_lamp` are two `Block`s (4-gt turn-off tick) [BlockRedstoneLight:24-52]; `BlockTNT` primes on power
  in `onBlockAdded` / `onNeighborBlockChange` [BlockTNT:30-44, 66-76]; `BlockFalling` schedules a 2-gt tick and spawns
  `EntityFallingBlock` when `isAreaLoaded(±32)` and `canFallInto(pos.down())` [BlockFalling:25-71].

## Entities and mutable `Block.minX..maxZ` bounds
- **Mutable block bounds** [Block:102-107, 287-316]: `Block.minX..maxZ` are shared per-`Block` fields initialized at class load
  (`BOUNDS_INIT` in `boxes18.h`). `Block.getCollisionBoundingBox` reads them directly. `BlockSlab` updates them only in
  `addCollisionBoxesToList` (when `world.getBlockState(pos).getBlock() == this`) [BlockSlab:39-69]; `BlockTrapDoor` updates them in
  `getCollisionBoundingBox` only when `world.getBlockState(pos).getBlock() == this` [BlockTrapDoor:54-100]; `BlockAnvil` never updates
  them during collision (`[0,1]^3` unit cube) [BlockAnvil:77-84]; `BlockPistonExtension` adds head + core boxes in
  `addCollisionBoxesToList` and resets its bounds to `[0,1]^3` [BlockPistonExtension:94-104] (and does not override
  `getCollisionBoundingBox`). `BlockPistonMoving.getBoundingBox` [BlockPistonMoving:167-210] calls
  `carried.getCollisionBoundingBox(world, pos, state)` while `pos` holds `piston_extension`, so carried slabs and trapdoors inherit
  the last bounds left on their `Block` (`tests/scenarios/mutable_bounds`), and an extending head TE shrinks `[0,1]^3`.
- **Collision & movement** [World:943-1026; Entity:351-714]: `getCollidingBoundingBoxes` scans `x in [floor(minX), floor(maxX+1))`,
  `z in [floor(minZ), floor(maxZ+1))`, `y in [floor(minY)-1, floor(maxY+1))`, plus other pushable carts when moving a cart; axis order
  `Y`, `X`, `Z`; `BlockSlime.onLanded` negates `motionY < 0` with **no `0.8` factor** [BlockSlime:27-33]; `doBlockCollisions` presses
  unpowered detector rails.
- **Piston entity launch** [TileEntityPiston:58-96]: `var1 = extending ? 1 - v1 : v1 - 1`; queries `getEntitiesWithinAABBExcludingEntity`
  on `BlockPistonMoving.getBoundingBox(..., var1, facing)` (chunk `x`, chunk `z`, section `0..15`, insertion order [World:2304-2364;
  Chunk:762-806]); if `pistonState == slime && extending`, sets velocity along `facing` axis to `±1.0`; else calls
  `moveEntity(v2 * fx, v2 * fy, v2 * fz)` (`float * int` widened to `double`).
- **Falling block & TNT**: `EntityFallingBlock` [EntityFallingBlock:39-167] spawns at `(x + 0.5, y, z + 0.5)` (no `(1 - h)/2` offset),
  clears matching block at `fallTime == 0`, applies `-0.04F` gravity, `moveEntity`, **`*= 0.98F` before the `onGround` branch**, and
  has no `below == AIR` early return; anvil landing with `ceil(fallDistance - 1) > 0` stops with `253`. `EntityTNTPrimed`
  [EntityTNTPrimed:19-72] takes ignition angle `0` [H] and explodes on post-decrement `fuse-- <= 0` (`253`).
- **Minecarts** [EntityMinecart:180-723; Furnace; Container; Hopper]: kills when `posY < -64.0` [189-191]; rail `MATRIX`, slopes,
  powered rail boost/brake, drag (`0.96F`, container `0.98F + (15 - signal)*0.001F`, furnace push), `MathHelper` `SIN_TABLE` and
  `atan2` tables (`boxes18.h`), cart-cart collision trig `rotationYaw * (float)Math.PI / 180.0F` [679], hopper pulling from 1 container
  above (`≥ 2` sources -> `253`).

## 1.12 vs 1.8.9 summary
| topic | 1.12.2 (`MC1.12/Core_tnt`) | 1.8.9 (`MC1.8/Core_tnt`) |
|---|---|---|
| observers & glazed terracotta | present (`observedNeighborChanged`, flag 16, `PUSH_ONLY`) | absent in 1.8.9 |
| scheduled-tick cap | 65,536 / gt | 1,000 / gt [WorldServer:470] |
| piston retract start | queues event 1 only | writes `EXTENDED=false` (flags 2) then queues event 1 [BlockPistonBase:84] |
| piston `doMove` | captures `getActualState` before loop; clears moved with flags 2 | reads raw state inside reverse loop; clears moved/destroyed with `setBlockToAir` flags 3; notifies `pistonPos` too [BlockPistonBase:337-397] |
| rail-notify TNT duper | duplicates TNT | primes TNT and moves air (no duplicate) |
| rail support & mobility | `isTopSolid` (retracted piston / UP head solid); `Detector` updates connected rails | `doesBlockHaveSolidTopSurface` (pistons/heads not solid); normal push mobility; `Detector` skips connected rails |
| block collision boxes | immutable `AxisAlignedBB` per state | shared mutable `Block.minX..maxZ` (`anvil` `[0,1]^3`; carried slab/trapdoor inherit stale bounds) |
| piston vs entities | `moveCollidedEntities` (`0.51` clamp, `MOVING_ENTITY`, base fix, retract opposite dir) | `launchWithSlimeBlock` (`+0.0625F` extending, `0.25F` finish, always `pistonFacing`, slime sets `v = ±1` only when extending) |
| slime landing bounce | `-motionY * 0.8` for non-living | `-motionY` (no `0.8` factor) [BlockSlime:27-33] |
| falling block & TNT | spawn `y + (1 - h)/2`; `below == AIR` early return; `--fuse <= 0` | spawn `y`; `*= 0.98F` before `onGround`; no early return; `fuse-- <= 0` |
| entity idle timeout | 300 gt without players | 1,200 gt without players [WorldServer:444-448] |
