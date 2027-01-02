# MCB1.7.3/Core_rails: specification notes (Beta 1.7.3 code reading, oracle-verified)

All refs `[Class:lines]` are lines of the MCP-named decompile `ai/Other_MC_version/src_b173/net/minecraft/src` (client `Minecraft` is in
`.../client/`); 1.8.9 refs are lines of `ai/Other_MC_version/src_1_8/net/minecraft` as cited in `MC1.8/Core_tnt/SPEC.md`.
Tags: [P'] = checked tick by tick against the real Beta 1.7.3 code on generated scenarios (see README); [H] = stated, not checked.
Beta has no server jar: singleplayer runs `World` inside the client, so the "tick" is `Minecraft.runTick`.

## Tick phases [P']
`Minecraft.runTick` calls `theWorld.updateEntities()` **first** and `theWorld.tick()` after it [Minecraft:1136-1141]. `tick()` increments the world
time and runs `TickUpdates(false)` [World:1676-1679] (random block ticks and `updateBlocksAndPlayCaveSounds` need players: skipped). So per tick:
1. `updateEntities` [World:1094-1184]: entity loop by index (new entities tick in the same pass; chunk entity lists re-filed after each tick
   [World:1198-1261]), then the tile-entity loop (`field_31055_L` = processing flag: `setBlockTileEntity` goes to the pending list,
   `removeBlockTileEntity` only invalidates; invalid TEs are dropped from the list and from the chunk map afterwards; pending TEs are added at the end).
2. world time + 1.
3. `TickUpdates(false)` [World:1854-1882]: at most 1000 entries, ordered by `(scheduledTime, tickEntryID)` [NextTickListEntry:39-49]; only the
   detector rail has `updateTick` in this block set.
There is **no block-event queue**: `World.playNoteAt` calls `Block.playBlock` at once [World:2246-2251], so a piston extends / retracts *inside*
`onNeighborBlockChange`.

## Setters [P']
- `Chunk.setBlockID` [Chunk:270-303]: no-op if the id is unchanged; writes the id, calls `oldBlock.onBlockRemoval` (still sees the **old metadata**),
  zeroes the metadata, calls `newBlock.onBlockAdded`.
- `Chunk.setBlockIDWithMetadata` [Chunk:231-267]: no-op only if id and metadata are equal; `onBlockRemoval(old)` runs even for the same id with other
  metadata; `onBlockAdded(new)` uses the local id (not a re-read after nested changes: a rail can run `onBlockAdded` on an already removed cell, which is a
  `NullPointerException` in `RailLogic.<init>` = out of scope 253).
- `World.setBlockMetadata` has no hooks; `setBlockMetadataWithNotify` notifies the neighbours [World:341-350]; `notifyBlocksOfNeighborChange` order
  W E D U N S, recursive [World:423-439]. World height 128: reads outside `0..127` are air, writes are ignored [World:224-231, 281-296].

## Pistons [BlockPistonBase:65-396; BlockPistonMoving; BlockPistonExtension; TileEntityPiston:74-132] [P']
- Metadata: bit 8 = extended, `meta & 7` = facing (0 D, 1 U, 2 N, 3 S, 4 W, 5 E) [PistonBlockTextures:5-8]. A per-block-instance flag `field_31048_b`
  ignores neighbour changes while the block executes its own event [BlockPistonBase:65-70, 124-202].
- `func_31043_h` [78-93]: powered and not extended and `func_31045_h` (scan up to 13 cells, `y` in 1..126, `canPushBlock`, a destroyable block ends the
  line) -> sets metadata `facing | 8` and plays event 0; unpowered and extended -> metadata `facing`, event 1. `func_31041_f` [95-122]: the 6 faces
  except `facing`, the own cell, `y+2`, and the 4 sideways cells at `y+1` (quasi-connectivity), all via `isBlockIndirectlyProvidingPowerTo`.
- Event 0 [337-396]: moves up to 12 blocks with **raw** `setBlockAndMetadata(pistonMoving)` + a `TileEntityPiston` (extending, head flag 0), no
  neighbour update; a destroyable block (lever) is removed with `setBlockWithNotify(0)`; then the head cell gets a moving block carrying
  `pistonExtension`; finally `setBlockMetadataWithNotify(base, meta | 8)`.
- Event 1 [124-202]: finishes a TE at the head cell, base -> moving block (retracting TE, head flag 1); sticky: pulls from `pos + 2*dir` (or finishes an
  extending same-facing moving block there and pulls nothing); normal: `setBlockWithNotify(head, 0)` with the instance flag cleared.
- `canPushBlock` [279-302]: obsidian excluded (not in the block set); a piston base is movable only while unextended; hardness `-1` (moving piston),
  immovable material (pistons, head) and tile entities are immovable; mobility 1 (lever) is destroyed when it ends the line, never pulled by a sticky piston
  [BlockPistonBase:279-302]. Rails override mobility to 0 [BlockRail:255-257].
- `TileEntityPiston.updateEntity` [112-132]: `last = progress`; if `last >= 1` push entities (`1.0F, 0.25F`), invalidate, set the stored block (with
  notify); else `progress += 0.5F` and, only when extending, push entities by `progress - last + 0.0625F` [74-98]. `func_31011_l` (finish early) [100-110].
- Collision: base always full cube, head 2 boxes per facing [BlockPistonExtension:86-127], moving piston: stored block's box shifted by `-dir * progress`
  [BlockPistonMoving:91-103, 130-147].

## Power [P']
`isBlockIndirectlyProvidingPowerTo` [World:2053-2060]: normal cube -> `isBlockGettingPowered` (5 neighbours, `isIndirectlyPoweringTo`), else
`isPoweringTo`. Normal cube = `isBlockNormalCube` [World:1550-1553]: stone, sponge, soul sand, glowstone, double slab (not glass, fence, stairs, single
slab, rails, lever, pistons). Lever [BlockLever:208-231]: `isPoweringTo` = bit 8 (any side), `isIndirectlyPoweringTo` directional by attachment.
Detector rail [BlockDetectorRail:43-50]: weak = bit 8, strong only upwards.

## Rails [BlockRail:1-258; RailLogic:1-354; BlockDetectorRail:1-81] [P']
Powered and detector rails use the same `BlockRail` code (`isPowered` flag). `onNeighborBlockChange` [94-150]: support = normal cube below (and beside
for slopes) else removed; powered rail: power = own cell or the cell above indirectly powered, or the powered-rail line search (depth < 8 in each
direction [159-252]); other rails re-shape only when a power-capable neighbour appears and there are exactly 3 adjacent tracks. `RailLogic` shapes 0-9
(`func_792_a`, `func_788_d`, `handleKeyPress` accept-if-not-full semantics of Beta). Detector rail: `onEntityCollidedWithBlock` (when off) and the
20-tick `updateTick` (when on) query minecarts in `bb(x+0.125, y, z+0.125, x+0.875, y+0.25, z+0.875)` and notify the cell and the cell below.

## Other blocks [P']
Sponge: removal notifies **all 125 cells** of its 5x5x5 cube [BlockSponge:23-34] (so everything within 3 blocks gets an update). Stone slab: `onBlockAdded`
merges a slab placed on a slab of equal metadata into a double slab [BlockStep:49-63]. Trapdoor: support = normal cube behind it (`meta & 3`); powered
by `isBlockIndirectlyGettingPowered` when a power-capable neighbour changes, toggles bit 4 [BlockTrapDoor:93-134]. Lever [BlockLever:89-205]: pops without
an adjacent normal cube / without its attached cube; `blockActivated` toggles bit 8 and notifies the cell and the attached cube. Fence (box height 1.5),
soul sand (box height 0.875, slows `motionX/Z` by 0.4), glass, glowstone, stone: plain blocks.

## Entities: minecarts [EntityMinecart:185-513, 556-615, 667-739; Entity:253-497] [P']
- `onUpdate` order: `motionY -= 0.04F`; on a rail: slope acceleration `0.0078125`, direction projection, unpowered-powered-rail brake (`0.5`, stop below
  `0.03`), clamp `0.4`, `moveEntity`, furnace push (`0.8F` / `0.9F`, `0.04`), `0.96F` drag, slope / sub-block position correction (`func_514_g`), powered-rail
  boost (`0.06`, start `0.02` against solid cubes); off a rail: clamp, ground friction `0.5`, `moveEntity`, air drag `0.95F`. Then every other minecart within
  `expand(0.2F, 0, 0.2F)` gets `applyEntityCollision` with the Beta bug `d14 = dx * other.motionZ + dz * other.prevPosX` (`MathHelper.sqrt_double` returns a float).
  There is **no speed cap of 2.0** in Beta. Furnace fuel uses the minecart's `Entity.rand` (seeded in the oracle and in the C driver; the LCG is exact).
- `Entity.moveEntity` [253-497]: Y, then X, then Z against `World.getCollidingBoundingBoxes` [World:878-916] (cells x, z, y; blocks then entities within
  0.25); no step-up; `posY = minY + yOffset`; motion zeroed on blocked axes; `onEntityCollidedWithBlock` loop (detector rail, soul sand).
- Chunk entity lists: 8 vertical sections of 16 blocks, query order chunk x, chunk z, section, insertion order [Chunk:350-389, World:1899-1933].
- `getEntitiesWithinAABB(EntityMinecart.class)` (detector rail) and the `instanceof EntityMinecart` push loop ignore boats.

## Rotation [EntityMinecart:465-490; EntityBoat:267-294; World:1206; Entity:123-126] [P']
- `World.updateEntityWithOptionalForce` sets `prevRotationYaw = rotationYaw` before `onUpdate` [World:1206]; `setRotation` stores `yaw % 360.0F`.
- Minecart: if the horizontal move (`prevPos - pos`) has squared length > 0.001, `yaw = (float)(atan2(dz, dx) * 180 / PI)`, + 180 if the flip flag
  `field_856_i` is set; if the change since `prevRotationYaw`, wrapped to [-180, 180), is >= 170 or < -170: yaw += 180 and the flag toggles. Pitch = 0.
- Boat: target `(float)(atan2(dz, dx) * 180 / PI)` (or the current yaw if it did not move), change wrapped to [-180, 180) and clamped to +-20 per
  tick, `yaw = (float)(yaw + change)`. No flip flag.
- `Math.atan2` on Java 8 delegates to `StrictMath.atan2` (fdlibm 5.3), not libm: ported as `jatan` / `jatan2`. Yaw never feeds back into motion
  (only riders, rendering, saving, multiplayer smoothing read it).

## Entities: boats [EntityBoat:1-354; Entity:158-234, 673-703] [P']
- Size 1.5 x 0.6, `yOffset = 0.3`; `getBoundingBox` returns its box, so a boat is solid to every moving entity (added twice by
  `getCollidingBoundingBoxes`: as `getBoundingBox` and as the mover's `getCollisionBox`, harmless) [World:878-916].
- `onUpdate` (singleplayer, no rider, no water): `Entity.onEntityUpdate` (no water / lava / fire here; `posY < -64` kills, the update still runs);
  water fraction of 5 slices = 0, so `motionY += 0.04F * -1`; clamp 0.4 on x / z; halve on ground; `moveEntity`; splash-particle loop when the
  horizontal speed > 0.15 (only `Entity.rand` draws); if collided horizontally AND horizontal speed after the move > 0.15 the boat dies (drops
  ignored), else drag `0.99F / 0.95F / 0.99F`; rotation (above); every other boat within `expand(0.2F, 0, 0.2F)` gets `Entity.applyEntityCollision`
  (`abs_max` distance >= 0.01F, `sqrt_double` float, push 0.05F each way); the snow-clearing loop has no effect (no snow in the set).

## 1.8.9 vs b1.7.3
| topic | 1.8.9 | b1.7.3 |
|---|---|---|
| world / block data | `IBlockState`, 256 high [World:257-297] | id + 4-bit metadata, 128 high [World:224-231, 281-296; Chunk:231-303] |
| tick | server: `tick` (tickUpdates, block events), then `updateEntities` [WorldServer:156-202, 443-453] | client: `updateEntities` first, then `tick` [Minecraft:1136-1141; World:1676-1679] |
| block events | double-buffered queue, run at the end of the tick [WorldServer:848-887] | none: `playNoteAt` runs `playBlock` immediately [World:2246-2251] |
| scheduled ticks | `(time, priority, id)`, cap 1000 [NextTickListEntry:44-56] | `(time, id)`, cap 1000, delay only when `blockID > 0` [World:1070-1092, 1854-1882; NextTickListEntry:39-49] |
| setBlock | `setBlockState` flags, `breakBlock` / `onBlockAdded` on state change [Chunk:472-538] | `setBlockID` keeps old metadata during `onBlockRemoval`, zeroes it after [Chunk:270-303] |
| piston check | queues event, retract sets `EXTENDED=false` first [BlockPistonBase:76-87] | metadata set, event played **inside** the neighbour update [BlockPistonBase:78-93, 124-202] |
| piston move | `BlockPistonStructureHelper` (slime, limit 12), blocks cleared with `setBlockToAir` [BlockPistonBase:319-400] | linear scan of up to 13 cells, raw `setBlockAndMetadata` of moving blocks, no neighbour update [BlockPistonBase:304-396] |
| quasi-connectivity | 5 faces of `pos.up()` [BlockPistonBase:89-111] | y+2 and the 4 sideways cells at y+1 [BlockPistonBase:95-122] |
| piston entity push | `launchWithSlimeBlock`, slime launches [TileEntityPiston:58-131] | `func_31010_a`, plain `moveEntity` only [TileEntityPiston:74-98] |
| rails | `BlockRailBase.Rail`, activator rail, `RailLogic` limits 8 [BlockRailBase:134-136] | `RailLogic` / `BlockRail`, no activator rail, limit < 8 [BlockRail:159-252; RailLogic:1-354] |
| minecart | speed cap 2.0, hopper cart, yaw read by cart-cart collision | no cap, 3 carts (+ furnace fuel RNG), bugged cart-cart push; yaw (+ flip flag) only cosmetic [EntityMinecart:185-513, 465-490, 667-739] |
| boat | (not in the MC1.8 model) | on land: breaks on a horizontal hit with > 0.15 speed left, yaw +-20 per tick, boat-only pushes [EntityBoat:128-318] |
| power block | redstone block available | lever (added to this model as the only trigger source) [BlockLever:158-231] |
