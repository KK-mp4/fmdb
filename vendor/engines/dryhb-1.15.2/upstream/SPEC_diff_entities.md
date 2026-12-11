# SPEC_diff_entities: Core_tnt C engine, entities and collision, 26.3 -> 1.15.2

> Status (2026-12-11): pre-port reading notes written before the C was changed [H]. Where they disagree with the oracle, the
> oracle (real 1.15.2 code) and the C are right. The 26.3 tables named here were replaced by blockshapes115.h / mthtables115.h.

Scope: `c/engine/ument.h`, `c/engine/umvox.h`, `c/engine/mthtables.h`, `c/engine/blockshapes.h`.
26.3 refs are the ones cited in the C comments (`ai/src/net/minecraft`).
1.15 refs are `ai/Other_MC_version/src_1_15/net/minecraft/...` (paths below are relative to `net/minecraft/`).
Line numbers were read with `sed`/`grep -n` on the 1.15 files. Items marked [H] were not re-read line by line.

Legend: SAME = behaviour identical (1.15 ref given). DIFFERENT = the C must change (see "Must change" list).

## 1. Verification of PREP.md "NEXT STEP (b)" findings

| PREP item | Result |
|---|---|
| 3 PistonMovingBlockEntity | CONFIRMED. `implements TickableBlockEntity` (PMBE:26), `tick()` 288, `finalTick()` 267, `moveCollidedEntities` 86, `moveStuckEntities` 166, honey check `isStickyForEntities` 191. |
| 8 Entity storage / order | CONFIRMED and refined (see table rows for ServerLevel, Level.getEntities, updateChunkPos). Entity tick order = `entitiesById` insertion order (ServerLevel:143, loop 351). Query order = chunk x, chunk z, section y, insertion order (Level:793-811, LevelChunk:491-513). |
| 9 VoxelShapes | PARTLY. Class family exists in 1.15 (`world/phys/shapes/*`). `VoxelShape.collideX` algorithm = SAME. `Shapes.findBits` and `Shapes.create` DIFFERENT. Two collision code paths in 1.15 (stream/Legacy and LevelReader walk) are DIFFERENT from the C (single 26.3 path). `Block.getCollisionShape` takes a `CollisionContext` (BlockState:184). |
| 12 TNT | CONFIRMED. `PrimedTnt(Level,...)` draws `var1.random.nextDouble()` with `Level.random = new Random()` (Level:78, unseeded; PrimedTnt:31-44). The C's "random = 0" is an oracle injection, not 1.15 behaviour. |
| 13 Minecarts | CONFIRMED. No MinecartBehavior classes. `AbstractMinecart` holds the logic (tick 193, moveAlongTrack 324, getPos 545, push 616). |
| 15 Mth tables | PARTLY. `Mth.sin/cos` use float arithmetic (`10430.378F`, `16384.0F`, Mth:24-30). The table formula `(float)Math.sin(i*2pi/65536)` is at Mth:11-15 [H: table bits same as the 26.3 dump]. |

## 2. Function table

Columns: C function | 26.3 ref (from C comment) | 1.15 ref | SAME/DIFFERENT | note

### 2a. ument.h: helpers and math

| C function | 26.3 ref | 1.15 ref | SAME/DIFFERENT | note |
|---|---|---|---|---|
| mthEqual | Mth:162-164 | Mth.equal Mth:149-151 | SAME | |
| mthSign, mthFrac, dist2, lenSqr, isVecZero, axisStepOrder | (Mth/Vec3) | Vec3 helpers | SAME (value) | axisStepOrder is 26.3 move ordering; 1.15 uses a different order (see entCollide / collideWithShapes). |
| mthClamp | Mth:106-108 | Mth.clamp(double) Mth:89-95 | SAME | |
| mthCeil, mthFloorF | Mth | Mth.ceil Mth:63-71, Mth.floor(float) Mth:40-43 | SAME | |
| mthSin | Mth (float) | Mth.sin Mth:24-26 | DIFFERENT | 1.15: `SIN[(int)(var0 * 10430.378F) & 65535]`, product in FLOAT. C computes `i * 10430.378350470453` in double. Must do `float` product. |
| mthCos | Mth (float) | Mth.cos Mth:28-30 | DIFFERENT | 1.15: `SIN[(int)(var0 * 10430.378F + 16384.0F) & 65535]`, float arithmetic. |
| mthFastInvSqrt | Mth:fastInvSqrt | Mth.fastInvSqrt Mth:328-334 | SAME | |
| mthAtan2 | Mth:391-437 | Mth.atan2 Mth:277-~327; ASIN/COS tables Mth:473-476 | SAME [H] | Same algorithm and table formula. Re-dump check with the 1.15 tables. |
| mthWrapDegreesF | Mth:wrapDegrees(float) | Mth.wrapDegrees(float) Mth:157-168 | SAME | |
| entBS, entIx, entDim | (C-only / EntityType) | EntityType dims | SAME [H] | 0.98F x 0.98F falling block; minecart 0.98 x 0.7 |
| largeShape | BlockBehaviour:567-569, 957-958 | BlockState.hasLargeCollisionShape BlockState:96-98 | SAME | cache null (moving piston) = true, as C |
| speedFactorB | Blocks:4760 | Blocks.HONEY_BLOCK speedFactor(0.4F) Blocks:2081 | SAME | |
| bounceB | Blocks:3039 | none (slime uses SlimeBlock.bounceUp SlimeBlock:33-38) | DIFFERENT | No getBounceRestitution in 1.15. Replace with bounceUp semantics (see restitute). |
| isCart | C-only | minecart classes | SAME | |
| entMakeBB | Entity:488-494 | Entity.setPos Entity:297-306 (bb from width/2F) | SAME | Used by setPos. Not used by move (see entMove). |
| entCheckBox | C-only capacity | - | SAME | C-only |
| entSetPosRaw | Entity:3945-3966; PersistentEntitySectionManager:387-404 | Entity.setPosRaw Entity:2787-2791 (x,y,z only); ServerLevel.updateChunkPos ServerLevel:619-637 | DIFFERENT | 1.15 setPosRaw never touches bb or chunk. Chunk/section relocation happens only in updateChunkPos, called after the entity's own tick (ServerLevel:571-592). C moves the section immediately. |
| entSetPos | Entity:483-486 | Entity.setPos Entity:297-306 | SAME | |
| entNew | Entity:281-320; ServerLevel:317-325 | Entity ctor | SAME | Only id order matters. |
| entAdd | ServerLevel:969-1010 | ServerLevel.add ServerLevel:954-968 | DIFFERENT (minor) | Spawn during the entity phase goes to `toAddAfterTick` (ServerLevel:145, 398) and is invisible to queries until after the loop. Same tick ordering. |
| entDiscard | Entity:4084-4096, 421-443 | Entity.remove | SAME | Removed from chunk in the entity loop remove step (ServerLevel:~365-372). Effect only differs if another entity discards a later entity (none in this model). |
| entCompact | C-only | - | SAME | |
| entQuery | EntitySectionStorage:37-62; EntitySection:31-55 | Level.getEntities Level:793-811; LevelChunk.getEntities LevelChunk:491-513; addEntity LevelChunk:329 | DIFFERENT | Order key: 1.15 = chunk x, chunk z, section y, then list insertion order. Insertion is re-appended on chunk/section change at updateChunkPos (ServerLevel:619-637). C sorts by sec and seq updated at setPos time. |
| entBlockCollisions | BlockCollisions:41-108 | CollisionGetter.getBlockCollisions CollisionGetter:71-~110 | SAME [H] | Same cell set, same x-fastest Cursor3D order, same type-1/type-2 filters (`hasLargeCollisionShape`, `MOVING_PISTON`). Shapes use CollisionContext in 1.15 (BlockState:184). |
| entCollisionShapes | EntityGetter:54-72; AbstractMinecart.canCollideWith | EntityGetter.getEntityCollisions EntityGetter:53-63; AbstractMinecart.getCollideAgainstBox AbstractMinecart:125-127; Entity.getCollideBox Entity:936 (null) | SAME | Carts only (other.isPushable and mover is cart). Non-cart movers get no entity shapes in 1.15 (default getCollideAgainstBox returns null, Entity:1617). |
| collideWithShapes | Entity:1284-1302 | Entity.collideBoundingBoxLegacy Entity:728-758 and Entity.collideBoundingBox Entity:761-805 | DIFFERENT | See Must change #3: two 1.15 paths, different axis order and different per-shape coordinates. |
| entCollide | Entity:1177-1206 | Entity.collide Entity:635-705 | DIFFERENT | 1.15: if >= 2 nonzero components use Legacy (stream, entity shapes first, then blocks); else use LevelReader walk. maxUpStep = 0 so the step code is unreachable (SAME). Also C's `move` gating (below) differs. |
| findSupportingBlock | CollisionGetter:138-153 | none | DIFFERENT | 26.3 only. 1.15 has no supporting-block search. |
| checkSupportingBlock | Entity:710-730 | none | DIFFERENT | 26.3 only. Feeds stuck-piston test (sup clause) that 1.15 does not have. |
| getOnPos | Entity:1098-1115 | Entity.getOnPos Entity:557-572 | DIFFERENT | 1.15: `(floor x, floor(y - 0.2F), floor z)`; if that block is air and the block below is FENCES/WALLS/FenceGate, return below. No support-block logic. |
| blockSpeedFactor | Entity:1123-1131; AbstractMinecart:248-252 | Entity.getBlockSpeedFactor Entity:582-592; getBlockPosBelowThatAffectsMyMovement Entity:594-596 | DIFFERENT | 1.15: block at floor(pos) honey 0.4 wins; else if 1.0 use block at `(x, minY - 0.5000001, z)`. No minecart-on-rail special case (AbstractMinecart does not override). |
| limitPistonMovement | Entity:1137-1168 | Entity.limitPistonMovement Entity:602-633 | SAME | |
| causeFallDamage | FallingBlockEntity:257-285 | FallingBlockEntity.causeFallDamage FallingBlockEntity:195-219 | SAME | Anvil RNG (`Entity.random` nextFloat, Entity:149 nanoTime seed) stays out of scope. Damage formula: `Mth.ceil(fd-1)`, `min(Mth.floor(k*amount), max)`. |
| checkFallDamage | Entity:1598-1616; Block:485-488 | Entity.checkFallDamage Entity:923-933; Block.fallOn Block:672-674; SlimeBlock.fallOn SlimeBlock:16-21; HoneyBlock.fallOn HoneyBlock:39-47 | DIFFERENT (minor) | 1.15: `fallDistance = (float)(fallDistance - var1)` when moving up (no water branch in model). fallOn dispatched on block at getOnPos. Use float cast and 1.15 getOnPos block. |
| entGravity | FallingBlockEntity:144-147; AbstractMinecart:275-278 | FallingBlockEntity.tick FallingBlockEntity:94+ (`add(0,-0.04,0)`); PrimedTnt.tick PrimedTnt:59+; AbstractMinecart.tick AbstractMinecart:193+ | SAME | |
| entAirDrag | Entity:1577-1579; AbstractMinecart:397-400 | FallingBlockEntity.tick `scale(0.98)`; minecart comeOffTrack AbstractMinecart:306-322 (`scale(0.95)`) | SAME | |
| restitute | Entity:841-892 | Block.updateEntityAfterFallOn Block:676-678 (zero y); SlimeBlock.updateEntityAfterFallOn SlimeBlock:25-31; SlimeBlock.bounceUp SlimeBlock:33-38; Entity.move Entity:456-478 (zero vx/vz on x/z collision) | DIFFERENT | 1.15 rule: if vy changed, call block.updateEntityAfterFallOn: slime `if vy < 0 then vy = -vy * 0.8` (non-living); others `(x, 0, z)`. Horizontal: `if var2.x != var3.x then vx = 0` and `if var2.z != var3.z then vz = 0` (Entity:467-473 area). No 26.3 Mth.lerp drag/gravity formula. |
| addMovement | Entity:960-969 | none | DIFFERENT | 26.3 movement list. 1.15 has no movement recording. Remove. |
| entMove | Entity:736-833 | Entity.move Entity:427-523 | DIFFERENT | Many differences. See Must change #1 and #2. Key: 1.15 moves bb with `bb.move(m)` then `setLocationFromBoundingbox` (Entity:806-812), and only if `lenSqr(m) > 1e-7` (Entity:447-456); C recomputes bb from pos and has an extra `||` branch. |
| honeyInside | HoneyBlock:56-125 | HoneyBlock.entityInside HoneyBlock:51-59; isSlidingDown HoneyBlock:61-78; doSlideMovement HoneyBlock:86-96 | DIFFERENT | 1.15 uses raw `vy`: `if vy >= -0.08 return`; slide: `if vy < -0.13 {k = -0.05/vy; vx*=k; vz*=k}; vy = -0.05; fallDistance = 0`. C uses 26.3 `oldY = vy/0.98 + 0.08`. |
| entityInside | BlockBehaviour entityInside; DetectorRailBlock:48-57 | BlockState.entityInside via Entity.checkInsideBlocks Entity:827-870; DetectorRailBlock.entityInside DetectorRailBlock:48-54 | DIFFERENT | 1.15 visits every block of the deflated box `[min+0.001, max-0.001]` (x outer, z inner) after each move and in minecart tick. No swept travel. |
| stepVisit | Entity:1353-1425 | Entity.checkInsideBlocks Entity:827-870 | DIFFERENT | Visited-set and max-iteration logic do not exist in 1.15. |
| esetAdd, betweenCorners, clipPoint, aabbClip, furthestCorner, addCollisionsAlongTravel, forEachBlockBetween, checkInsideStep | BlockGetter:173-297; BlockPos:519-599; AABB:298-399 | none | DIFFERENT | 26.3 swept-travel machinery. Not present in 1.15. Remove. |
| checkInsideBlocks | Entity:1320-1351 | Entity.checkInsideBlocks Entity:827-870 | DIFFERENT | Rewrite as the 1.15 box loop. Called from Entity.move (Entity:525) and from AbstractMinecart.tick. |
| applyEffectsList | Entity:989-1015 | stepOn: Block.stepOn Block:610; SlimeBlock.stepOn SlimeBlock:42-50; then checkInsideBlocks | DIFFERENT | Slime stepOn formula SAME (`|vy| < 0.1` -> xz *= 0.4 + |vy|*0.2). It runs inside move (Entity:472-478) before checkInsideBlocks, using getOnPos (1.15). |
| applyEffectsFromBlocks | Entity:943-954 | none | DIFFERENT | 26.3 only. Remove. Falling blocks and TNT rely on move-time checkInsideBlocks in 1.15. |
| mcSize | MinecartChest:40-42; MinecartHopper:42-45 | MinecartChest.getContainerSize MinecartChest:33-35 (27); MinecartHopper.getContainerSize MinecartHopper:49-51 (5) | SAME | |
| mcIsFurnace | MinecartFurnace:38-41 | MinecartFurnace class | SAME | |
| mcMaxSpeed | OldMinecartBehavior:398-401; MinecartFurnace:69-72 | AbstractMinecart.getMaxSpeed AbstractMinecart:299-301 (0.4); MinecartFurnace.getMaxSpeed MinecartFurnace:73-75 (0.2) | SAME | 0.4 * 0.5 == 0.2 exactly. |
| entPush | Entity:1961-1966 | Entity.push(double,double,double) Entity:1267+ | SAME | |
| vNormalize | Vec3:87-90 | Vec3.normalize Vec3:34-37 (threshold 1.0E-4) | DIFFERENT (no effect here) | C threshold 1.0E-5F. Used only after dd >= 1e-4 in push, so no effect. Change to 1e-4 for fidelity. |
| mcApplyEffects | AbstractMinecart:425-433 | none | DIFFERENT | Old-behaviour wrapper. 1.15 has no separate call. Effects come from move and tick checkInsideBlocks. |
| entMoveAny | AbstractMinecart:406-423 | Entity.move Entity:427 | DIFFERENT | 1.15 AbstractMinecart does not override move. Remove the extra apply. |
| mcRailPos | AbstractMinecart:308-322 | AbstractMinecart.tick AbstractMinecart:203-208 (`if is(RAILS) at y-1 then y--`) | SAME | |
| mcGetPos | OldMinecartBehavior:303-350 | AbstractMinecart.getPos AbstractMinecart:545-597 | SAME | Same offsets 0.0625, 0.5; same progress formula. |
| mcSignal | AbstractContainerMenu:766-782; Mth:545-548 | AbstractContainerMenu.getRedstoneSignalFromContainer AbstractContainerMenu:586-605 | SAME | `floor(sum(count / min(64,itemMax)) / size * 14) + (any ? 1 : 0)`. 1.15 has no lerpDiscrete; same number. |
| mcSlowdown | AbstractMinecart:484-492; AbstractMinecartContainer:100-113; MinecartFurnace:84-106 | AbstractMinecart.applyNaturalSlowdown AbstractMinecart:539-543; AbstractMinecartContainer.applyNaturalSlowdown AbstractMinecartContainer:163-171; MinecartFurnace.applyNaturalSlowdown MinecartFurnace:102-114 | DIFFERENT (furnace) | Containers SAME (`0.98 + (15-signal)*0.001`, no super call). Base SAME. Furnace different: see Must change #6. |
| mcConductor | AbstractMinecart:480-482 | AbstractMinecart.isRedstoneConductor AbstractMinecart:535-537 | SAME [H] | |
| mcMoveAlongTrack | OldMinecartBehavior:95-263 | AbstractMinecart.moveAlongTrack AbstractMinecart:324-533 | SAME | Body matches (slide 0.0078125, exits, halt/powered rail, slowdown inside, getPos y-correct, yaw). Result depends on entMove which differs. Furnace override changes the push (MinecartFurnace:86-100). |
| mcComeOffTrack | AbstractMinecart:383-395 | AbstractMinecart.comeOffTrack AbstractMinecart:306-322 | SAME | Uses the 1.15 move, so entMove differences flow through. |
| mcActivate | MinecartHopper:47-53 | AbstractMinecart.activateMinecart AbstractMinecart:303-304; MinecartHopper.activateMinecart | SAME [H] | |
| mcPushOther | AbstractMinecart:549-583 | AbstractMinecart.push(Entity) AbstractMinecart:616-684 | SAME | Checked: 0.1F, 0.5, dot >= 0.8F, furnace branches, averaging branch all match. `pushthrough` = 0 in model. |
| mcPush | AbstractMinecart:514-547 | AbstractMinecart.push(Entity) AbstractMinecart:616-684 | SAME | `1e-4F` threshold, `1/dd` clamp, 0.1F, 0.5. |
| mcPushAndPickup | OldMinecartBehavior:357-384 | AbstractMinecart.tick AbstractMinecart:265-296 | SAME (effect) | 1.15 Minecart: `getEntities(this, bb.inflate(0.2F,0,0.2F), pushableBy)` then startRiding/push; other carts: `getEntities(...)`, `!hasPassenger && isPushable && AbstractMinecart` then push. With cart-only entities the net pushes are the same. |
| mcHopperAdd | HopperBlockEntity:281-348, 399-401 | HopperBlockEntity.addItem(Container,Container,ItemStack,Direction) HopperBlockEntity:230-252; tryMoveInItem HopperBlockEntity:266-~290 | SAME [H] | Slot-order: first empty or mergeable slot. |
| mcHopperConsume | MinecartHopper:97-117; HopperBlockEntity:217-264, 366-397 | MinecartHopper.tick MinecartHopper:90-108; suckInItems MinecartHopper:110-118; HopperBlockEntity.suckInItems(Hopper) HopperBlockEntity:181-198; getSourceContainer HopperBlockEntity:313-317; getContainerAt(Level,x,y,z) HopperBlockEntity:341-380 | DIFFERENT | (a) source = container at `(x, y+1.5, z)` (getLevelY = y+0.5 then +1.0) with box +-0.5 (HopperBlockEntity:341-380); (b) `random.nextInt(n)` on Level.random is called even for one candidate (HopperBlockEntity:374-380), consuming Level.random; (c) cooldown quirk: `lastPosition = BlockPos.ZERO` (MinecartHopper:23), so while the hopper is not at block (0,0,0) it resets cooldown each tick and sucks every tick; at (0,0,0) `cooldownTime--` applies (MinecartHopper:90-108). |
| mcTick | Minecart:65-75; MinecartHopper:83-88; MinecartFurnace:49-67; AbstractMinecart:280-302; OldMinecartBehavior:49-93 | AbstractMinecart.tick AbstractMinecart:193-297; MinecartFurnace.tick MinecartFurnace:~ (after super, fuel-- then push=0 when fuel<=0) | DIFFERENT | 1.15 order: gravity; rail check; moveAlongTrack or comeOffTrack; activator if ACTIVATOR_RAIL; `checkInsideBlocks()`; yaw from xo/zo; yaw flip; `setRot`; push-and-pickup. No mcApplyEffects. Hopper suck after this. |
| detectorMinecartIn | DetectorRailBlock:154-163 | DetectorRailBlock.checkPressed DetectorRailBlock:77-107; getInteractingMinecartOfType DetectorRailBlock:160-162; getSearchBB DetectorRailBlock:164-173 | DIFFERENT (precision) | 1.15 search box uses `x + 0.2F` (float literal), `x + 1 - 0.2F`. C uses double 0.2. Also 1.15 schedules a block tick while powered (DetectorRailBlock:105-107) and uses setBlock flags 3 + updateNeighborsAt (:89-92). |
| fbFall | FallingBlockEntity:82-105; FallingBlock.falling | FallingBlock.tick FallingBlock:33-45; FallingBlockEntity ctor FallingBlockEntity:57-68; AnvilBlock.falling AnvilBlock:77-79 | DIFFERENT | (a) ctor sets `y + (1.0F - getBbHeight()) / 2.0F` = `y + 0.01` (FallingBlockEntity:60-62); C uses `y`. (b) 1.15 does NOT clear the block at spawn: `addFreshEntity` (FallingBlock:43) and the first entity tick does `removeBlock(pos, false)` (FallingBlockEntity:~99-104). C does setBlock(AIR, 3, 512) at spawn. (c) ctor sets `yo = y` unshifted. Setting it in tick changes nothing. |
| fbTick | FallingBlockEntity:149-250 | FallingBlockEntity.tick FallingBlockEntity:94-193; removeBlock first tick | DIFFERENT | Structure matches for landing (`0.7, -0.5, 0.7`; `BlockPos(this)`; `time > 600` discard; `scale(0.98)`). Differences: first-tick removeBlock (above); move via 1.15 move; placement uses `setBlock(pos, state, 3)`; C 512 flag [H]. Anvil landing `onLand` cosmetic. |
| tntPrime | TntBlock:79-97; PrimedTnt:66-76 | TntBlock.prime (TntBlock); PrimedTnt ctor PrimedTnt:31-44 | DIFFERENT | Ignition direction = `var1.random.nextDouble() * (float)(2pi)` with Level.random unseeded (Level:78; PrimedTnt:35). Oracle must inject a fixed value. C sets 0.0 [H]. Ctor sets vel `(-sin*0.02, 0.2F, -cos*0.02)` and fuse 80 (PrimedTnt:35-38). |
| tntTick | PrimedTnt:99-125 | PrimedTnt.tick PrimedTnt:59-~84 | DIFFERENT | 1.15 order: gravity; `move(SELF)` (which runs checkInsideBlocks); `scale(0.98)`; `if onGround * (0.7,-0.5,0.7)`; `life--`; `if life <= 0` remove + explode. No applyEffects call. |
| entityPhase | ServerLevel:436-457, 836-847; EntityTickList:46-64 | ServerLevel.tick entity loop ServerLevel:351-396; tickNonPassenger ServerLevel:571-592 | SAME (ordering) | Snapshot-like (new entities deferred), removed skipped, insertion order. 1.15 also sets oldPos before tick (ServerLevel:575) and calls updateChunkPos after tick (ServerLevel:588-591 area). |
| pmGetMovement | PistonMovingBlockEntity:214-230 | PistonMovingBlockEntity.getMovement PistonMovingBlockEntity:221-237 | SAME | |
| pmArea | PistonMath:7-26 | PistonMath.getMovementArea PistonMath:7-~25 | SAME | |
| pmMoveByProgress | PistonMovingBlockEntity:104-106, 232-239 | PistonMovingBlockEntity.moveByPositionAndProgress PistonMovingBlockEntity:239-246 | SAME (representation) | C stores progress in halves; 1.15 progress 0..1 with +0.5 per tick. Equivalent. |
| moveEntityByPiston | PistonMovingBlockEntity:176-183 | PistonMovingBlockEntity.moveEntityByPiston PistonMovingBlockEntity:153-163 | DIFFERENT | 1.15: NOCLIP ThreadLocal set, `move(PISTON, delta*dir)`, NOCLIP cleared. No applyEffects, no movement removal. C's extra calls are 26.3-only. |
| fixEntityWithinPistonBase | PistonMovingBlockEntity:241-253 | PistonMovingBlockEntity.fixEntityWithinPistonBase PistonMovingBlockEntity:248-261 | SAME | Logic matches: `d = getMovement(box, opp, bb)+0.01`, `di` with intersect, `|d-di| < 0.01`, `min(d,dp)+0.01`, move with step=opp. |
| vs_toAabbs | VoxelShape:117-134 | VoxelShape.toAabbs VoxelShape:100-104 -> forAllBoxes VoxelShape:82-98 -> BitSetDiscreteVoxelShape.forAllBoxes (mergeNeighbors) | SAME [H] | |
| pistonEntities | PistonMovingBlockEntity:118-208 | PistonMovingBlockEntity.moveCollidedEntities PistonMovingBlockEntity:86-151; moveStuckEntities PistonMovingBlockEntity:166-180 | DIFFERENT | (a) bounding AABB = `getMinMaxPiecesAABB` union that starts at [0,1] (PistonMovingBlockEntity:199-219), not the exact shape bounds; (b) collision-related state for a retracting source piston = PISTON_HEAD with `SHORT` = see vs_movingShape; (c) stuck test drops the `sup` clause (matchesStickyCritera PistonMovingBlockEntity:182-189); (d) stuck box top 1.5000000999999998 (PistonMovingBlockEntity:173). See Must change #5. |
| (inline) stuck box constant | PistonMovingBlockEntity:192-200 | PistonMovingBlockEntity.moveStuckEntities PistonMovingBlockEntity:166-180 (`1.5000000999999998`) | DIFFERENT | C `1.5000010000000001`. |
| (inline) sticky criteria | PistonMovingBlockEntity:195-199 | matchesStickyCritera PistonMovingBlockEntity:182-189 | DIFFERENT | 1.15: `getPistonPushReaction()==NORMAL && onGround && x/z inside`. No supporting-block clause. |
| (inline) limit / restore of piston head shape | PistonMovingBlockEntity:108-116 | getCollisionRelatedBlockState PistonMovingBlockEntity:77-84 | DIFFERENT | 1.15: `PISTON_HEAD` with TYPE STICKY/DEFAULT and FACING; no SHORT, so no progress dependence here. |

### 2b. umvox.h: VoxelShape machinery

| C function | 26.3 ref | 1.15 ref | SAME/DIFFERENT | note |
|---|---|---|---|---|
| vs_zrange, vs_fullWide, vs_setEmpty, vs_copy, vs_isEmpty | C-only / DiscreteVoxelShape:69-75 | DiscreteVoxelShape isFullWide | SAME | |
| vs_get | OffsetDoubleList:14-16 | OffsetDoubleList | SAME | |
| vs_findIndex | CubeVoxelShape:17-21; VoxelShape:154-156; Mth:524-539 | VoxelShape.findIndex VoxelShape:106-114; CubeVoxelShape.findIndex CubeVoxelShape:18-21 | SAME | CUBE fast path = `clamp(floor(coord*size), -1, size)` (1.15 floors first, then clamps; same result). Moved shapes use binary search. |
| vs_firstFull, vs_lastFull | BitSetDiscreteVoxelShape bounds | DiscreteVoxelShape bounds | SAME [H] | |
| vs_min, vs_max | VoxelShape:29-37 | VoxelShape.min/max VoxelShape:26-34 | SAME | |
| vs_slab | collideX cell test | VoxelShape.collideX VoxelShape:188 (isFullWide with AxisCycle) | SAME | |
| vs_collide | VoxelShape:247-306 | VoxelShape.collide VoxelShape:184-186; collideX VoxelShape:188-~260 | SAME | Algorithm matched line by line (min/max with 1e-7, findIndex bounds, `var23 >= -1e-7`, return on first full slab). The LevelReader path is different (see vs_blockCollision). |
| vs_collideList | Shapes:232-242 | Shapes.collide(Axis, AABB, Stream) Shapes:273-282 | SAME (stream/Legacy path) | The LevelReader path Shapes:287-383 is DIFFERENT (see Must change #3). |
| vs_move | VoxelShape:85-94 | VoxelShape.move VoxelShape:61-70 | SAME | |
| vs_findBits | Shapes:102-120 | Shapes.findBits Shapes:117-133 | DIFFERENT | 1.15: `abs(v*2^b - floor(v*2^b)) < 1.0E-7` (floor, unscaled tolerance). C: round, tolerance `1e-7 * iv`. Different accept set near grid points. |
| vs_create | Shapes:52-96 | Shapes.create(AABB) Shapes:57-115 | DIFFERENT (small) | Follows findBits. 1.15 also returns `block()` / `empty()` on zero bits depending on `contains(0.5,0.5,0.5)` (Shapes:61-63). C has no centre test. Effectively same for box in [0,1]. C normalises empty to EMPTY; 1.15 keeps a CubeVoxelShape. Same behaviour. |
| vl_equals | fastutil DoubleList.equals | DoubleList equals | SAME | |
| vs_list | OffsetDoubleList / CubePointRange | VoxelShape.getCoords + OffsetDoubleList | SAME | |
| vs_merger | Shapes:295-317 (createIndexMerger) | Shapes.createIndexMerger Shapes:449-470 | SAME | Same CubePointRange test, `cost * size <= 256`, NonOverlapping and Identical branches. |
| vs_joinUnoptimized | Shapes:joinUnoptimized | Shapes.joinUnoptimized Shapes:151-~200 | SAME [H] | |
| vs_optimize | VoxelShape:optimize | VoxelShape.optimize VoxelShape:72-80 | SAME [H] | |
| vs_join, vs_or | Shapes:join, or | Shapes.join / Shapes.or Shapes:139-150 | SAME | |
| vs_joinIsNotEmpty | Shapes:joinIsNotEmpty | Shapes.joinIsNotEmpty Shapes:204-272 | SAME | Includes the separated-box early exit (Shapes:221-229) and 3 IndexMerger passes. |
| vsh_add, vsh_init, vsh_find, vs_stateShape, vs_supportShape | C-only table lookup | BlockState.getCollisionShape BlockState:180-186 | DIFFERENT | 1.15 has no `getBlockSupportShape`. The table is keyed by 26.3 states; must be regenerated. |
| vs_movingShape | PistonMovingBlockEntity:347-375 | PistonMovingBlockEntity.getCollisionShape PistonMovingBlockEntity:341-373 | DIFFERENT | Structure SAME (or of source-head and moved state; NOCLIP early return; extended progress). Head SHORT: 1.15 `SHORT = extending != (1.0F - progress < 4.0F)`, which is always `!extending` since 1.15 progress is 0..1 (PMBE:~357-358). C: `extending != (1 - progress < 0.25)`. |
| vs_blockCollision | BlockState.getCollisionShape; MovingPistonBlock:100-103 | BlockState.getCollisionShape(BlockGetter,BlockPos,CollisionContext) BlockState:184-186; PistonMovingBlockEntity.getCollisionShape PistonMovingBlockEntity:341 | DIFFERENT | 1.15 passes an entity CollisionContext (`CollisionContext.of(entity)`, CollisionGetter:71-~85); C passes `CollisionContext.empty()`. Only context-dependent shapes differ [H]. |

### 2c. Tables

| C file | 26.3 source | 1.15 source | SAME/DIFFERENT | note |
|---|---|---|---|---|
| mthtables.h MTH_SIN_BITS | Mth SIN (26.3) | Mth.SIN Mth:11-15 `(float)Math.sin(i*PI*2/65536)` | SAME [H] | Re-dump from 1.15 JVM to confirm. |
| mthtables.h MTH_ASIN_BITS, MTH_COS_BITS | Mth ASIN_TAB/COS_TAB | Mth static init Mth:473-476 (`asin(i/256)`, `cos(asin)`) | SAME [H] | |
| mthtables.h MTH_FRAC_BIAS_BITS | Mth.FRAC_BIAS | Mth.FRAC_BIAS | SAME | |
| blockshapes.h (BSH_SHAPES, BSH_KEYS, 620 keys, 66 shapes) | DumpShapes on 26.3 jar | DumpShapes on 1.15 jar | DIFFERENT (regenerate) | State set and shapes differ between 26.3 and 1.15. Regenerate with `BlockState.getCollisionShape(EmptyBlockGetter, ZERO, CollisionContext.empty())`. Drop the support-shape column (no `getBlockSupportShape` in 1.15). |
| ITEMS, MC_EXITS | Item kinds; RailShape exits | AbstractMinecart.EXITS AbstractMinecart:49-68 | SAME | MC_EXITS checked row by row against the 1.15 EXITS map. |

## 3. Must change in C (ordered by importance)

1. **Entity.move (ument.h entMove, entCollide, restitute, checkFallDamage, getOnPos, blockSpeedFactor).** Rewrite to 1.15 Entity.move (Entity:427-523):
   - `collide`: follow Entity:635-705. Use the Legacy path (Entity:728-758) if at least two components are nonzero, else the walk path (Entity:761-805). Remove `axisStepOrder` ordering.
   - Position: `bb = bb.move(m)` then `p = center(bb)` (`setLocationFromBoundingbox`, Entity:806-812). Do not recompute bb from pos. Move only when `lenSqr(m) > 1e-7` (Entity:447-456).
   - `horizontalCollision` / `verticalCollision` / `onGround` as Entity:455-458 (onGround = verticalCollision && m.y < 0 only, no support search).
   - Then in order: `if vy changed -> block(getOnPos).updateEntityAfterFallOn` (Entity:472-473); fall damage with `getOnPos` block (Entity:459-461); zero vx/vz on axis collision (Entity:467-473); `stepOn` when onGround (Entity:476-478); `checkInsideBlocks()` (Entity:525); then `v *= speedFactor` on x,z (Entity:533).
   - Delete checkSupportingBlock, findSupportingBlock, noBlocks, hasSup, sup, getOnPos(26.3 form), restitute's 26.3 formula, and the bounce using `bounceB` (use SlimeBlock.bounceUp: `vy = -vy * 0.8` when `vy < 0`, non-living).
   - getOnPos: floor(y - 0.2F) with the air + fence/wall/gate rule (Entity:557-572). speedFactor below-block: `(x, minY - 0.5000001, z)` (Entity:594-596).
2. **Inside-block effects (checkInsideBlocks, honeyInside, applyEffects*, stepVisit family, addMovement).** Replace with 1.15 `Entity.checkInsideBlocks` (Entity:827-870): loop x outer, z inner, y middle over `[min+0.001, max-0.001]` (box deflated), call `state.entityInside` for each. Keep honey (HoneyBlock:51-96, raw vy formulas, `fallDistance = 0`) and DetectorRail (DetectorRailBlock:48-54). Delete the movement list and all 26.3 swept-travel code. Remove mcApplyEffects / entMoveAny extra apply (AbstractMinecart has no move override in 1.15). Minecart tick calls checkInsideBlocks once (AbstractMinecart:~245-250 region, see tick at :193).
3. **Collision (collideWithShapes, vs_blockCollision, vs_collideList).** Implement both 1.15 paths:
   - Legacy (Entity:728-758): axes Y, then Z if `|x| < |z|` else X, then the other of X/Z; per-shape values come from shapes offset by block position (C's existing `vs_collideList` with offsets matches this path).
   - Walk (Entity:761-805 / Shapes.collide LevelReader Shapes:287-383): block cells visited in axis order with shape evaluated on the **block-relative** AABB (`aabb.move(-x,-y,-z)`), entity shapes evaluated after the block loop with the absolute box. Rounding differs from the Legacy path, so the C needs both.
   - The entity-shape list order is entity first in Legacy (Entity:1239-1245 concat) and last in walk.
4. **FallingBlockEntity spawn and first tick (fbFall, fbTick).** (a) Spawn y = `pos.y + (double)((1.0F - 0.98F) / 2.0F)` (FallingBlockEntity:60-62). (b) Do not set AIR at spawn. Remove the block on the first entity tick with `removeBlock(pos, false)` (flags 3) before the move (FallingBlockEntity:94-~104). (c) Landing placement `setBlock(pos, state, 3)` (FallingBlockEntity:~128-142); remove the 512 flag [H].
5. **Piston entity logic (pistonEntities, moveStuck, matchesSticky, vs_movingShape).**
   - Collided AABB: `getMinMaxPiecesAABB` union with [0,1] (PistonMovingBlockEntity:199-219) instead of the exact shape bounds.
   - Stuck box top: `1.5000000999999998` (PistonMovingBlockEntity:173). Current C constant `1.5000010000000001` is wrong.
   - Sticky test: `getPistonPushReaction() == NORMAL && onGround && x/z inside` (PistonMovingBlockEntity:182-189). Delete the supporting-block clause.
   - Moving-piston shape head SHORT: `!extending` (PMBE:~357-358 as decompiled). Replace `progress > 0.25` logic in vs_movingShape and getCollisionRelatedBlockState accordingly. Note the 1.15 collision-related state (PMBE:77-84) is a PISTON_HEAD without SHORT.
   - moveEntityByPiston: drop applyEffects and removeLatestMovement (PMBE:153-163).
6. **Minecart furnace push (mcSlowdown furnace branch, mcMoveAlongTrack furnace override).** 1.15 MinecartFurnace:
   - `applyNaturalSlowdown` (MinecartFurnace:102-114): if `xPush^2+zPush^2 > 1e-7`: normalise push to unit length in place (`xPush /= len`), then `v.xz = v.xz*0.8 + push`, y = 0; else `v.xz *= 0.98`; then `super.applyNaturalSlowdown()` (0.96).
   - `moveAlongTrack` override (MinecartFurnace:86-100): after super, if `push^2 > 1e-4` and `horizontal v^2 > 0.001`, push = `v.xz / |v.xz| * |push|`. Replace the 26.3 calculateNewPushAlong block.
7. **Minecart tick and hopper (mcTick, mcHopperConsume).**
   - Hopper minecart: tick order MinecartHopper:90-108 (cooldown quirk with `lastPosition = BlockPos.ZERO`, MinecartHopper:23, 94-96); source via `HopperBlockEntity.getContainerAt` at (x, y+1.5, z) with +-0.5 box and `CONTAINER_ENTITY_SELECTOR` (HopperBlockEntity:341-380). The `random.nextInt(size)` on `Level.random` happens even for one candidate (HopperBlockEntity:374-380): the model must consume one `nextInt(n)` from the level random per container pick, or document it as out of scope with the rest of the random use.
   - Model `lastPosition` quirk: hopper at block (0,0,0) only.
8. **Entity storage and query order (entSetPosRaw, entQuery, entAdd, entDiscard).**
   - Section change: only at updateChunkPos after the entity's own tick (ServerLevel:619-637, called from :571-592). Model this: keep `sec` as of the last update and re-append only then.
   - Query order: chunk x, chunk z, section y, insertion order (Level:793-811, LevelChunk:491-513). Keep C's sort but use the deferred section key.
   - Entities spawned during the entity phase: not visible to queries until after the loop (`toAddAfterTick`, ServerLevel:145, 398).
9. **Mth.sin / Mth.cos (mthSin, mthCos).** Use float arithmetic: `float p = (float)i * 10430.378F; (int)p & 65535`; cos: `(float)i * 10430.378F + 16384.0F` in float (Mth:24-30). Callers pass float values (yRot * (float)(PI/180), Mth:28).
10. **PrimedTnt ignition (tntPrime, tntTick).** Oracle must reproduce the 1.15 Level.random value (`Level.random` is `new Random()` at Level:78, unseeded). Keep the chosen fixed value explicit (currently 0.0). Tick order per PrimedTnt:59-84 (move, scale 0.98, onGround friction, `life--`); remove applyEffects.
11. **Detector rail (detectorMinecartIn).** Use `(double)0.2f` for the search box (DetectorRailBlock:164-173). Add the scheduled tick while powered (DetectorRailBlock:105-107).
12. **VoxelShape bounds (vs_findBits, vs_create).** Use 1.15 findBits: `abs(v*2^b - floor(v*2^b)) < 1.0E-7` (Shapes:117-133). Keep the centre test for zero-bit shapes (Shapes:61-63).
13. **Tables (blockshapes.h).** Regenerate from the 1.15 jar with DumpShapes (shape set and state keys differ). Drop the support-shape column. Mth tables (mthtables.h): re-dump from the 1.15 JVM to confirm [H].
14. **Minor.** checkFallDamage: `fallDistance = (float)(fallDistance - ya)` (Entity:930-933). vNormalize threshold 1e-4 (Vec3:34-37). Minecart containers and furnace are otherwise SAME.

## 4. Notes on C-only capacity and out-of-scope items (unchanged)

Anvil damage roll (Entity.random nanoTime seed, FallingBlockEntity:191-192) and the hopper-minecart random choice with 2 or more candidates (HopperBlockEntity:374-380) remain out of scope. The 1.15 random choice also runs for a single candidate, so the oracle must match the random draw count if it is run with a fixed seed.

OVERVIEW: 1.15 entity physics is a different algorithm (move-time box checks, no support search, slime bounce by vy*0.8, falling-block spawn offset and first-tick removal, 1.15 piston bounds and sticky rules, furnace push normalisation), so entMove, the inside-block path, the furnace branch, and the piston/falling entity code must be rewritten, with umvox collideX kept and the shape tables regenerated.
