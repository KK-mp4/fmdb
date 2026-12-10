# MC1.12/Core_tnt: specification notes (1.12.2 code reading)

Source: ai/Other_MC_version/src_1_12 (carpet 1.12 + RSMM MCP source; refs `[Class:lines]` are lines of these files; carpet
code is ignored, carpet settings taken at their default, listed in RESUME.md). Ground truth for checks: the vanilla
server_1_12.jar through oracle/WSim.java.

## Name map (26.3 / Mojang -> 1.12 MCP)
| 26.3 | 1.12 |
|---|---|
| Level / ServerLevel | World / WorldServer |
| setBlock(pos, state, flags) | setBlockState(pos, state, flags) [World:387-455] |
| BlockState / Block | IBlockState / Block |
| neighborChanged / updateNeighborsAt | neighborChanged / notifyNeighborsOfStateChange [World:576-606] |
| updateShape (shape updates) | none; observers: observedNeighborChanged via updateObservingBlocksAt [World:555-563] |
| onPlace / affectNeighborsAfterRemoval | onBlockAdded / breakBlock (only when the Block changes) [Chunk:617-678] |
| ScheduledTick / LevelTicks | NextTickListEntry, TreeSet + HashSet [WorldServer:714-771, 895-985] |
| BlockEventData queue | blockEventQueue[2] double buffer [WorldServer:1459-1516] |
| PistonBaseBlock / PistonStructureResolver | BlockPistonBase / BlockPistonStructureHelper |
| PistonHeadBlock / MovingPistonBlock | BlockPistonExtension (piston_head) / BlockPistonMoving (piston_extension) |
| PistonMovingBlockEntity | TileEntityPiston |
| PushReaction NORMAL/DESTROY/BLOCK/PUSH_ONLY/IGNORE | EnumPushReaction same names (26.3: PUSH_PULL/POPPED/IMMOVEABLE/PUSH_ONLY) |
| isRedstoneConductor | isNormalCube [Block:377] |
| VoxelShape | AxisAlignedBB lists (addCollisionBoxToList) |
| Entity.move | Entity.move(MoverType, x, y, z) |

## Tick phases
MinecraftServer: worldserver.tick() then worldserver.updateEntities() [MinecraftServer:870,890].
WorldServer.tick [WorldServer:212-374]: worldTotalTime + 1 [284] -> tickUpdates(false) [303] -> updateBlocks (random ticks;
randomTickSpeed 0 assumed) [323] -> sendQueuedBlockEvents [356].
World.updateEntities [World:1666-1911]: loadedEntityList by INDEX (an entity spawned during the phase is ticked in the same
phase; dead ones removed in place) [1735-1793]; then tickableTileEntities by iterator [1817-1870] (processingLoadedTiles: TEs set
during the phase go to addedTileEntityList, added at the end [1880-1904]; invalid ones removed).
WorldServer.updateEntities: no players -> stops after 300 gt [WorldServer:806-812]: "always ticking" assumed [H] (oracle resets it).

## Scheduled ticks [WorldServer:714-771, 895-985; NextTickListEntry:20-81]
Entry (pos, block), equals = pos && Block.isEqualTo; order (time, priority, global id). scheduleUpdate: delay + totalTime;
dedupe on the HashSet (pending only). tickUpdates: move due entries (max 65536) to pendingThisTick, then run each: block at
pos still the same Block -> updateTick. isBlockTickPending looks at pendingThisTick.

## Block events [WorldServer:1459-1516]
Two lists; add dedupes against the CURRENT list (pos, id, param, block). Processing swaps lists: events added while
processing go to the other list and run in the next loop pass of the same tick. fireBlockEvent: Block at pos must match.

## setBlockState [World:387-455; Chunk:567-713]
Chunk: identical state object -> null (no-op). Store; if Block changed: old.breakBlock; then if Block changed: new.onBlockAdded
(after storage); TE creation for ITileEntityProvider when none. World: flag 2 -> client only; flag 1 -> notifyNeighborsOfStateChange(pos,
OLD block, true): neighborChanged W E D U N S, then observedNeighborChanged W E D U N S [World:576-606]; else if !(flags & 16):
updateObservingBlocksAt only. Light (lamp) irrelevant. No shape updates. Updates are recursive depth-first calls.
neighborChanged(pos, block, from) -> state.neighborChanged [World:679-722]; observedNeighborChanged only reaches observers [724-770].
Power: getRedstonePower(pos, face) = isNormalCube ? getStrongPower(pos) (max over 6 dirs of strong power, D U N S W E,
early exit at 15) : weak power [World:3230-3304]; isBlockPowered checks D U N S W E [3306-3332].

## Pistons
BlockPistonBase [BlockPistonBase:149-598]: neighborChanged / onBlockAdded (TE null) / onBlockPlacedBy -> checkForMove: power
(QC, 6 dirs except facing, own pos DOWN, then pos.up() all but DOWN) [256-297]; extend: resolver canMove -> blockEvent(0,
facing); retract: blockEvent(1, facing) [177-238]. eventReceived [306-389]: re-check power (power & id 1 -> set EXTENDED
true flags 2, return false; no power & id 0 -> false); id 0: doMove(true) then set EXTENDED flags 3; id 1: clear TE in front,
set piston pos to moving piston (TYPE from stickiness) flags 3 + TE(pistonState from param meta, retracting, source); sticky:
pos+2 moving piston extending same facing -> clear it (no pull); else pull if not air, canPush, NORMAL or a piston;
non-sticky: setBlockToAir(front).
canPush [409-466]: obsidian false; y bounds; non-pistons: hardness -1 false, BLOCK false, DESTROY -> destroyBlocks, PUSH_ONLY ->
facing == p5; extended pistons false; any block with a TileEntity false (note blocks!).
doMove [476-598]: retract: setBlockToAir(pos + dir) first; resolver; list1 = getActualState of each; destroy loop (reverse,
drop + set AIR flags 4); move loop (reverse): set AIR flags 2, then dest = moving piston(FACING = dir, TYPE default normal)
flags 4 + TE(actual state, dir, extending, source false); extending: front = moving piston(TYPE sticky?) flags 4 + TE(head,
source true); then notify (no observers) for destroyed (reverse), moved (reverse), and the head pos with PISTON_HEAD.
Resolver [BlockPistonStructureHelper:29-238]: only SLIME_BLOCK is sticky; push limit 12.
TileEntityPiston [TileEntityPiston:446-498]: update: lastProgress = progress; >= 1 -> remove TE, invalidate, if block is
moving piston: setBlockState(pistonState, 3) + neighborChanged(pos, block, pos); else progress += 0.5 (moveCollidedEntities
first), clamp 1. clearPistonTileEntity [408-441] (lastProgress < 1): progress = lastProgress = 1, remove TE, invalidate, if
moving piston: setBlockState(pistonState, 3) + neighborChanged.
BlockPistonMoving [BlockPistonMoving:60-225]: breakBlock -> TE.clearPistonTileEntity; no TE created by the block.

## Blocks (milestone 2) [BlockRailBase, BlockRail, BlockRailPowered, BlockRailDetector, BlockFenceGate, BlockWall, BlockLeaves, BlockTNT, BlockFalling]
Rails: neighborChanged pops without top-solid support (also the ascending side); BlockRail.updateState re-places only for a power
source Block with 3 adjacent rails; powered / activator: findPoweredRailSignal up to distance 8, setBlockState flags 3 + notify below
(and above when ascending); detector: pressed by onEntityCollision (any entity), minecart search box (x+0.2 .. x+0.8 as floats),
scheduled tick 20, updateConnectedRails with the OLD state. breakBlock: ascending -> notify above; straight-only types -> notify pos and
below (this is the 1.12 TNT duper path). Gate: powered -> open (flags 2), in_wall = actual state. Wall: connections = actual state
(face shapes SOLID / MIDDLE_POLE_THICK / gate MIDDLE_POLE, piston-attach exceptions). Leaves: breakBlock sets check_decay (flags 4) in
the 3x3x3 cube; decay only on random ticks (off). TNT: onBlockAdded / neighborChanged with power -> EntityTNTPrimed(x + 0.5F, y,
z + 0.5F) + setBlockToAir. Falling: schedule 2 gt; tick: air below -> EntityFallingBlock (the block is removed on the entity's first
tick, not at spawn).

## Entities (milestone 3)
Entity loop by index over loadedEntityList (spawned entities tick in the same pass; dead removed in place); chunk relocation after
each update. Entity.move: piston delta clamp 0.51 per axis per gt; collision boxes y, x, z (World.getCollisionBoxes skips the corner
columns and the top layer of edge columns; minecarts also collide with other minecarts' boxes); onGround; updateFallState; slime
bounce (x 0.8 for non-living); doBlockCollisions (detector rails). Falling block, primed TNT, minecarts (getPos, moveAlongTrack, boost,
drag: 0.96 / container 0.98F + (15 - signal) * 0.001F / furnace push), cart-cart collision (MathHelper sin / cos tables; addVelocity
also adds 0.0 to motionY, turning -0.0 into +0.0), hopper minecart pulling (lastPosition is always ORIGIN: pulls every gt).

## 26.3 vs 1.12 (refs: 26.3 = ai/src, see ../../MC26.3/Core_tnt/SPEC.md; 1.12 = src_1_12)
| topic | 26.3 | 1.12 |
|---|---|---|
| neighbour updates | queued (CollectingNeighborUpdater) | direct recursion [World:576-722] |
| shape updates | updateShape (walls, gates, observers, coral, leaves) | none; observers via observedNeighborChanged [World:555-563,724-770], walls / gates via getActualState [BlockWall:190-198; BlockFenceGate:70-80] |
| setBlock side effects | onPlace / affectNeighborsAfterRemoval each state change | breakBlock / onBlockAdded only when the Block changes [Chunk:617-678]; notify with the OLD block [World:439] |
| scheduled ticks | LevelTicks (priority, subTickOrder) | NextTickListEntry TreeSet (time, priority, global id) [NextTickListEntry:59-81] |
| block events | one queue | two lists, swapped per pass [WorldServer:1475-1505] |
| tile entities | BE map, ticker list | World loaded / tickable / added lists, invalid TEs, processing flag [World:1802-1904, 2380-2478] |
| piston progress | 0.5 / gt (MovingPistonBlockEntity) | 0.5 / gt; pistonState = getActualState of the moved block [BlockPistonBase:494-499] |
| piston head update | head does not forward updates to its base | head forwards neighborChanged to its base [BlockPistonExtension:201-215] |
| immovable | IMMOVEABLE reactions, BEs | obsidian special case, hardness -1, BLOCK, any TileEntity block [BlockPistonBase:409-466] |
| sticky blocks | slime, honey | slime only [BlockPistonStructureHelper:74,115,157] |
| note block | state (instrument, note, powered) | TileEntityNote; no state change, no updates; immovable |
| lamp / trapdoor | lit property / powered property | two Blocks / no powered property [BlockTrapDoor:146-166] |
| entities storage | entity sections (signed long keys) | chunk entity lists, 16 sections [Chunk:801-856] |
| entity tick list | snapshot (adds wait a tick) | by index (adds tick the same pass) [World:1735-1793] |
| collision | VoxelShapes, grid-exact | AxisAlignedBB lists, y then x then z [Entity:785-849] |
| minecarts | OldMinecartBehavior | EntityMinecart 1.12 (MATRIX, getPos) [EntityMinecart:470-776] |
| TNT ignition | level random | Math.random [EntityTNTPrimed:64] |
| TNT duper | coral fan shape update | moved powered rail breakBlock [BlockRailBase:189-203] |

## Carpet settings met (all default to the vanilla path)
extendedConnectivity, updateSuppressionCrashFix, redstoneMultimeter(Legacy), doubleTileTickSchedulingFix, tileTickLimit 65536,
dimensionLoading, newLight, movableTileEntities, autocrafter, quasiConnectivity true, pistonClippingFix 0, pistonGhostBlocksFix off,
doubleRetraction, pushLimit 12, railPowerLimit 9 (= vanilla 8), duplicationFixMoving{TNT,Rail,Carpets}, duplicationFixGravityBlocks,
TNTDoNotUpdate, tntPrimerMomentumRemoved, TNTAdjustableRandomAngle, hardcodeTNTangle -1, TNTmovementOptimization, mergeTNT,
tntFuseLength 80, fallingMovementOptimization, renewablePackedIce, fastMovingEntityOptimization, blockCollisionsOptimization,
unloadedEntityFix, pocketPushing, observerPoweredTerracotta, noteBlockImitationOf1_13, mobsDontControlMinecarts. AxisAlignedBB.margin = 0.
No unclear default was met.
