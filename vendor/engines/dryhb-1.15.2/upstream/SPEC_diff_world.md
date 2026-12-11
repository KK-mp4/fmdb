# SPEC_diff_world: blocks and world, Minecraft 26.3 -> 1.15.2 (umengine.h)

> Status (2026-12-11): pre-port reading notes written before the C was changed [H]. Where they disagree with the oracle, the
> oracle (real 1.15.2 code) and the C are right. The 26.3 tables named here were replaced by blockshapes115.h / mthtables115.h.

Scope: umengine.h blocks/world layer (setBlock, neighbour updates, signals, scheduled ticks, block events,
block entities, pistons, rails, walls, and the model's block set). Entities and umrun.h are not covered.

Sources: 26.3 = ai/src/net/minecraft (C comments). 1.15.2 = ai/Other_MC_version/src_1_15/net/minecraft
(abbreviated below as `<Class>.java:line`, path = world/level/block/... or server/level/...).
Tags: [V] read in the 1.15 source at the cited lines. [H] not checked line by line.
Read-only pass; no engine code was changed or run.

## 0. Summary

The C block layer is a 26.3 transcription. Its structure (queued CollectingNeighborUpdater, recursion
limit 512, flag-gated removal hooks, WallBlock low/tall states, 26.3 piston head rules) does not exist in
1.15.2. The SIGNAL functions, the conductor set, the scheduled-tick and block-event machinery, the
tick phase order, the observer, lamp, note, trapdoor, fence gate, TNT, leaves, falling blocks, coral
shape logic and the piston resolver algorithm are the same in outcome.

PREP.md item checks: item 4 (no NeighborUpdater, no depth cap) CONFIRMED [V]. Item 2 (limit 12 in the
resolver) CONFIRMED [V]. Item 5 (per-tick cap 65536) CONFIRMED [V] (ServerTickList.java:50-58).
Item 3 ticking: CONFIRMED [V] (PistonMovingBlockEntity implements TickableBlockEntity :26).

## 1. C function table

| C function (umengine.h line) | 26.3 ref (C comment) | 1.15 ref | SAME/DIFFERENT | note |
|---|---|---|---|---|
| setBlock (994) | Level.setBlock | Level.java:158-219 | DIFFERENT | No recursionLeft in 1.15 (3-arg setBlock). Flag 1 = blockUpdated(OLD block) Level.java:201-206. Flag 16 skips shapes Level.java:208. Shapes: `flags & -2`, order old.indirect, new.neighbourShapes, new.indirect Level.java:209-212. onBlockStateChange :215. Guard `new == state` Level.java:187. The C `limit` is C-only fuel. |
| chunkSet (1006) | LevelChunk:271-354 | LevelChunk.java:252-312 | DIFFERENT | onRemove(old) is called for EVERY state change LevelChunk.java:287-288, not gated by flag 1/64 nor by block change. Then type re-check :293-296 (SAME). onPlace(new) :305-307 (SAME order). |
| onPlace (1030) | BlockState.onPlace dispatch | BlockState.java:220-222; PistonBaseBlock.java:99-105; ObserverBlock.java:90-100; BaseRailBlock.java:51-58; TntBlock.java:34-41; FallingBlock.java:19-22 | SAME | Per-block block-identity checks match C (rail/observer/piston/tnt). Piston getBlockEntity==null check (PistonBaseBlock.java:101) = C getBE<0. |
| affectRemoval (1059) | affectNeighborsAfterRemoval (rail, observer, head) | BaseRailBlock.java:122-133; ObserverBlock.java:104-112; PistonHeadBlock.java:114-126; MovingPistonBlock.java:53-60 | DIFFERENT | Gate wrong (see Must-change 2). Rail onRemove has NO block-identity check and runs when !isMoving: fires on same-type changes (e.g. powered-rail POWERED toggle). Head: base removed only if base is PISTON/STICKY and EXTENDED, any facing, any stickiness (PistonHeadBlock.java:117-124). Moving: finalTick if block changed (MovingPistonBlock.java:54-58). |
| neighborChanged (1078) | NeighborUpdater.neighborChanged | Level.java:298-326 (direct call); per block below | DIFFERENT (structure) | 1.15 calls BlockState.neighborChanged immediately, moved always false (Level.java:303 passes false). Per-block bodies: piston PistonBaseBlock.java:92-96; head PistonHeadBlock.java:144-150 (direct neighborChanged on base with source block); lamp RedstoneLampBlock.java:39-51; note NoteBlock.java:46-56; trapdoor TrapDoorBlock.java:113-127; gate FenceGateBlock.java:146-158; TNT TntBlock.java:43-49. Per-block bodies SAME except head (see table 2). |
| updateOrDestroy (1117) | Block:212-229 | Block.java:229-239 | SAME | air -> destroyBlock(pos, (flags&32)==0); else setBlock(pos, new, flags & -33). |
| destroyBlock (1126) | Level:274-293 | Level.java:231-245 | SAME | air -> false; drops ignored; setBlock(legacy air, 3). |
| updateNeighborsAt (1134) | ServerLevel:1176-1183 | Level.java:263-270 | DIFFERENT | 1.15 calls neighborChanged immediately, order W,E,D,U,N,S (Level.java:264-269; C UPDATE_ORDER SAME). |
| updateNeighbourShapes (1139) | BlockBehaviour:735-742 | Block.java:194-205 | SAME order, DIFFERENT timing | Order W,E,N,S,D,U (Block.java:75-77 = C SHAPE_ORDER). 1.15 applies updateShape and updateOrDestroy immediately, passing flags through. |
| addAndRun / runUpdates / innerRun / runNext (1146-1206) | CollectingNeighborUpdater:68-112, 95-105, 114-194 | none (Level.java:263-298 is direct) | DIFFERENT | 1.15 has no queue. Recursion is depth-first in place. Delete the queue (Must-change 1). |
| updateNeighborsInFront (1207) | ObserverBlock:80-86 | ObserverBlock.java (updateNeighborsInFront, called :48, :98) [H body] | SAME [H] | Body not read. Called from tick, onPlace, onRemove, updateShape paths. |
| checkIfExtend (1216) | PistonBaseBlock:93-114 | PistonBaseBlock.java:112-140 | SAME | sig/extended logic; the `progress < 0.5` test is C progressO < 1 (C progress scale is 2x 1.15's, PMBE :288-317). |
| triggerEvent (1241) | PistonBaseBlock:139-211 | PistonBaseBlock.java:167-252 | DIFFERENT | Extend path SAME (67 flags). Retract MOVING placement is flags 3 in 1.15 (PistonBaseBlock.java:196-203), not 276 (Must-change 6). Sticky-chain removal condition (:228-241) SAME. Head AIR removal (:237, :243) SAME (flags 3). |
| moveBlocks (1294) | PistonBaseBlock:257-357 | PistonBaseBlock.java:293-397 | DIFFERENT | (a) removal side effects: 1.15 runs onRemove inside setBlock(AIR,18) and setBlock(..,82); C runs affectRemoval after shape updates. (b) var21 indexing quirk (PistonBaseBlock.java:333-346, 379-390). (c) placements use flags 68 (PistonBaseBlock.java:338, 359); C uses 324 (256 is C-only "skip finalTick"; no effect here). (d) updateIndirectNeighbourShapes calls are no-ops (see section 3). |
| beFinalTick (1352) | PistonMovingBlockEntity:259-280 | PistonMovingBlockEntity.java:267-285 | SAME | 1.15: removeBlockEntity, then if block is MOVING: AIR (source) or updateFromNeighbourShapes(moved); setBlock(3); neighborChanged(pos). C equivalent via setBlock(3)+uSimple. |
| beTick (1368) | PMBE:291-324 | PistonMovingBlockEntity.java:287-317 | SAME | Progress 0,0.5,1 in 1.15 = C 0,1,2. Done: air -> setBlock(moved,84)+updateOrDestroy(3); else setBlock(67)+neighborChanged(pos). C matches. |
| blockTick (1394) | ServerLevel:829-834 | ServerLevel.tickBlock; per-block tick | SAME except falling y>=0 | Observer ObserverBlock.java:40-49; lamp RedstoneLampBlock.java:54-58; detector DetectorRailBlock.java:57-61; leaves LeavesBlock.java:40-43; falling FallingBlock.java:32-45 (adds `y >= 0`, C omits). |
| railOnPlaceUpdate (1546) | BaseRailBlock.updateState | BaseRailBlock.java:51-58 | SAME (timing DIFFERENT) | updateDir then neighborChanged(this, moved) if isStraight. 1.15 calls it immediately (see row neighborChanged). |
| railShouldBeRemoved / railNeighborChanged (1553-1609) | BaseRailBlock:61-100 | BaseRailBlock.java:61-100; RailBlock.java:21-26; PoweredRailBlock.java:141-153 | SAME except support test | Removal: setBlock(AIR, 3|moved) (1.15 removeBlock(pos,moved)). RailBlock.updateState uses the SOURCE Block (`var4.defaultBlockState().isSignalSource()`, RailBlock.java:22), C uses src. PoweredRail: setBlock(POWERED, 3) then updateNeighborsAt(below) and (above if slope) (PoweredRailBlock.java:146-151), same as C (flag 3 now triggers onRemove, see Must-change 2). |
| canSupportRigid (sturdyRigid 836-841) | BaseRailBlock:55-57 | Block.java:376-384 | DIFFERENT | 1.15 returns false when the block is in BlockTags.LEAVES (Block.java:378). C has no leaves test. |
| railUpdateDir / RailState.place (1504-1545) | RailState | RailState.java:208, :336 (setBlock 3 inside place/connect) | SAME [H] | Logic not re-derived. |
| detectorCheckPressed (1610) | DetectorRailBlock:75-108 | DetectorRailBlock.java:77-; onPlace :122-127 | DIFFERENT (argument) | checkPressed body SAME [H]. onPlace calls checkPressed(var1) with the ORIGINAL state; super.onPlace's updateDir result is a local in super (BaseRailBlock.java:53). C passes the post-updateDir state. |
| poweredRailSignal / sameRailWithPower (1563-1588) | PoweredRailBlock:23-118 | PoweredRailBlock.java:22-~130 (depth cap `var5 >= 8` at :24) | SAME [H] | Depth cap 8 V. Shape rules match in outline. |
| blockTicksPhase (1641) | LevelTicks:81-91 | ServerTickList.java:50-99; TickNextTickData.java:41-44 | SAME | Due ticks collected first (delay <= gameTime), then processed in order (delay, priority=NORMAL, counter). Ticks scheduled during processing run next tick. Cap 65536 :50-58. |
| scheduleTick (630) | ScheduledTickAccess:21-23 | ServerTickList.java:204-216 | SAME | Dedupe by (pos,type) against pending set. Counter increments even for dedupes (TickNextTickData ctor), as C subTick++. |
| blockEvent (646) | ServerLevel:1266-1268 | ServerLevel.java:1153-1155; BlockEventData.java:36-46 | SAME | Dedupe on pos, block, paramA, paramB (C: pos, type, b0, b1). |
| runBlockEvents (1657) | ServerLevel:1270-1295 | ServerLevel.java:1157-1183 | SAME | One FIFO (ObjectLinkedOpenHashSet) drained to empty; events queued while draining run in the same loop. doBlockEvent checks block identity :1178-1183. |
| tickBlockEntities (1670) | Level:527-547 | Level.java:448-512; addBlockEntity :415-430; setBlockEntity :706-726 | SAME (timing) [H] | 1.15: BEs created while ticking go to pendingBlockEntities, appended to the tick list after the loop (Level.java:494-511), ticked from the next call. C matches. Removed BEs dropped after their tick (:483-489) = C. |
| serverTick (1690) | ServerLevel:206-410 | ServerLevel.java:206-405 | SAME (block phases) | Order: blockTicks (:314-316), raids/trader (n/a), runBlockEvents (:325-326), handlingTick=false (:328), entities (:338-400), toAddAfterTick (:398), tickBlockEntities (:403). C handling flag set at start, cleared after block events (matches :208 and :327). |
| getBE / removeBlockEntity / removeTicker / updateTicker / newBE / setBlockEntity (657-724) | LevelChunk:371-454, 475-511, 721-741 | Level.java:676-690 (getBlockEntity, pending-first while updating), :706-726, :732-740 | SAME (effect) [H] | Pending-first lookup only while updating (Level.java:679-684). Ticker-slot reuse in C is a C detail. |
| isPushable (387) | PistonBaseBlock:254-291 | PistonBaseBlock.java:254-291 | SAME (outcome) | Obsidian explicit false (:256). Piston: pushable iff not extended (:280-284). MOVING: destroySpeed -1 (Blocks.java:335-337, strength(-1)). BLOCK/DESTROY/PUSH_ONLY switch (:272-279). Only obsidian mapping differs (table 3). |
| pushReaction (201-212) | BlockBehaviour:1022-1030 | Block.java:668-670; Material.java:79, 86, 88, 202-207; GlazedTerracottaBlock.java:24-26; BaseRailBlock.java:117-119 | DIFFERENT (minor) | 1.15 values: NORMAL, DESTROY (destroyOnPush), BLOCK (notPushable), PUSH_ONLY. No PUSH_PULL. Obsidian NORMAL (STONE; special-cased in isPushable). Rails NORMAL (override). See table 3. |
| resolve / addBlockLine / forward / branchLoop / addBranching / dirLoop / resolveLoop / reorder / stickyChain (453-548) | PistonStructureResolver:23-204 | PistonStructureResolver.java:37-202 | SAME (algorithm) [V] | Start check :40-47; addBlockLine :78-172 (chain, 12-limit at :98, :116, :164); reorder :174-185; addBranchingBlocks :187-202; resolve loop :53-58. C is restructured but matches the same rules. RESOLVER_FUEL / OOS are C-only. |
| hmIterOrder (549) | PistonBaseBlock HashMap (Maps.newHashMap, :306) | Vec3i.hashCode core/Vec3i.java:44-46 | [H] | Verify C emulation: HashMap default capacity 16, load 0.75, resize; hash (y + z*31)*31 + x. |
| signalB / directSignalB / signalAt / directSignalTo / hasSignal / hasNeighborSignal (157-375) | Level:900-960; SignalGetter | Level.java:900-948 | SAME | getDirectSignalTo = max over neighbours getDirectSignal(nbr, dir). getSignal(conductor) = getDirectSignalTo, else block.getSignal. hasNeighborSignal = any neighbour signal > 0. |
| conductor (157-160) | Block.isRedstoneConductor | Block.java:292-296 | SAME | Default: solidBlocking && full collision && !isSignalSource. Overrides: piston false (PistonBaseBlock.java:80-82), moving piston false (MovingPistonBlock.java:72-74), glass false (AbstractGlassBlock.java:24-26). Conductor set in C = full-solid non-source blocks (table 2). |
| signalSourceT (176) | isSignalSource | Block.java:628-630; ObserverBlock.java:76-78; DetectorRailBlock.java:43-45; PoweredBlock.java:14 | SAME | RSB, observer, detector rail. |
| pistonSignal (379) | PistonBaseBlock.getNeighborSignal | PistonBaseBlock.java:142-164 | SAME | Order and rules match (sides except facing, DOWN of self, above's sides except DOWN). |
| updateShape: leaves (889-933) | LeavesBlock.updateShape | LeavesBlock.java:50-58 | SAME | scheduleTick(1) when dist != 1 or DISTANCE differs. |
| updateShape: coral (889-933) | BaseCoralPlantTypeBlock.updateShape | BaseCoralPlantTypeBlock.java:62-70 | SAME outcome (state caveat) | DOWN and !canSurvive -> AIR. canSurvive = below isFaceSturdy(UP). Default state WATERLOGGED=TRUE (:24-26): see Must-change 9. |
| updateShape: falling (889-933) | FallingBlock.updateShape | FallingBlock.java:24-30 | SAME | scheduleTick(2) on every neighbour update. |
| updateShape: fence gate (889-933) | FenceGateBlock.updateShape | FenceGateBlock.java:53-63 | SAME | Axis test, in_wall = neighbour wall or opposite-side wall. |
| updateShape: wall (889-933) | WallBlock.updateShape | WallBlock.java:120-158; connectsTo :60-66 | DIFFERENT | 1.15 state is booleans UP,NORTH,EAST,SOUTH,WEST (+WATERLOGGED); no low/tall; no topUpdate. Must-change 4. |
| updateShape: observer (889-933) | ObserverBlock.updateShape | ObserverBlock.java:52-60, startSignal :62-65 | SAME | Schedules tick 2 when FACING==dir and not powered and not scheduled. |
| updateShape: head (889-933) | PistonHeadBlock.updateShape | PistonHeadBlock.java:129-134 | DIFFERENT (via canSurvive) | AIR when opp(dir)==FACING and !canSurvive. canSurvive differs (table 1 row headSurvives). |
| updateShape: note (889-933) | NoteBlock.updateShape | NoteBlock.java:40-44 | DIFFERENT (minor) | 1.15 recomputes instrument only for DOWN. C also for UP (AXIS[d]==1). Same result when state is consistent. |
| headSurvives / fittingBase (397-404) | PistonHeadBlock:137-141; :114-126 | PistonHeadBlock.java:114-141 | DIFFERENT | 1.15 canSurvive: base block is PISTON, STICKY_PISTON or MOVING_PISTON (any facing, any EXTENDED, any sticky); no facing/sticky equality. onRemove: base PISTON/STICKY and EXTENDED (any facing). Must-change 3. |
| leavesUpdateDistance (883) | LeavesBlock.updateDistance | LeavesBlock.java:60-71 | SAME | Direction order D,U,N,S,W,E; min(dist+1), stop at 1. |
| updateFromNeighbourShapes (935) | Block.updateFromNeighbourShapes | Block.java:211-227 | SAME [V order] | SHAPE order W,E,N,S,D,U. |
| playNote (940) | NoteBlock.playNote | NoteBlock.java:58-63 | SAME | blockEvent(pos,0,0) only if above is air. |
| noteInstrument / instrument (178-194, 406-410) | NoteBlockInstrument.byState | state/properties/NoteBlockInstrument.java:47-81 | SAME (outcome) | byState by block then material: CLAY block FLUTE, STONE BASEDRUM, SAND SNARE, GLASS HAT, WOOD BASS, else HARP. C table gives the same instrument for every model block (checked). Only updateShape scope differs (above). |
| tntPrime (956) | TntBlock.onPlace/neighborChanged + explode | TntBlock.java:34-49, 79-89 | SAME | Spawns PrimedTnt at pos, then removeBlock (flags 3). Entity side not covered here. |

## 2. Block table (model blocks)

| C id | Block (1.15) | Blocks.java | Props (1.15) | Push reaction (1.15) | Conductor (1.15) | Differences vs C |
|---|---|---|---|---|---|---|
| T_AIR | air | | | n/a | no | none |
| T_SAND | sandstone | :208 STONE | none | NORMAL | yes (full, solid) | none |
| T_FSAND | sand (falling) | :97 SAND material | none | NORMAL | yes | FallingBlock.onPlace/updateShape/tick (y>=0 in tick). Falls only into air (isFree). |
| T_GLASS | glass | :204 GLASS material | none | NORMAL | no (AbstractGlassBlock.java:24) | none (instrument HAT) |
| T_TERRA | cyan_glazed_terracotta | :1654 STONE | FACING | PUSH_ONLY (GlazedTerracottaBlock.java:24-26) | yes | none; C PR_PUSH correct |
| T_RSB | redstone_block | :988 METAL | none | NORMAL | no (isSignalSource) | none; signal 15 all sides (PoweredBlock.java:19-21) |
| T_SLIME | slime_block | :1125 CLAY | none | NORMAL | yes [H: full collision, no override seen] | sticky stickiness in resolver (SAME) |
| T_HONEY | honey_block | :2078 CLAY | none | NORMAL | no [H: non-full shape] | sticky; no slime-honey stick (resolver canStick SAME) |
| T_OBS | observer | :1549 STONE | FACING, POWERED | NORMAL | no (isSignalSource) | none (checks in table 1) |
| T_NOTE | note_block | :213 WOOD | INSTRUMENT, NOTE(0..24), POWERED | NORMAL | yes | updateShape DOWN only (table 1) |
| T_LAMP | redstone_lamp | :802 BUILDABLE_GLASS | LIT | NORMAL | yes | none |
| T_PISTON | piston | :285 PISTON material | FACING, EXTENDED | BLOCK (Material notPushable, Material.java:88) | no (PistonBaseBlock.java:80-82) | isPushable special case (not extended) |
| T_STICKY | sticky_piston | :268 PISTON material | FACING, EXTENDED | BLOCK | no | as piston; resolver/stickiness |
| T_HEAD | piston_head | :286 PISTON material | FACING, TYPE, SHORT | BLOCK | no | canSurvive/onRemove (Must-change 3) |
| T_MOVING | moving_piston | :335 PISTON, strength -1 | FACING, TYPE | BLOCK (+ destroySpeed -1, not pushable) | no (MovingPistonBlock.java:72-74) | onRemove finalTick (SAME) |
| T_TRAP | iron_trapdoor | :1131 METAL | FACING, OPEN, HALF, POWERED, WATERLOGGED [H names] | NORMAL | no [H: non-full] | none (neighborChanged SAME) |
| T_SLAB | oak_slab | :1386 WOOD | TYPE (bottom/top/double), WATERLOGGED | NORMAL | double only [H] | none |
| T_GATE | oak_fence_gate | :753 WOOD | FACING, OPEN, POWERED, IN_WALL | NORMAL | no [H] | none (SAME) |
| T_WALL | cobblestone_wall | :829 (copy of COBBLESTONE, STONE) | UP, NORTH, EAST, SOUTH, WEST (booleans), WATERLOGGED | NORMAL | no [H] | DIFFERENT: C uses 3-valued sides (low/tall) and topUpdate. Must-change 4. |
| T_RAIL | rail | :462 DECORATION | SHAPE (10 values), WATERLOGGED [H] | NORMAL (BaseRailBlock.java:117-119, despite destroyOnPush material) | no | isStraight=false (RailBlock.java:16); support test (table 1) |
| T_PRAIL | powered_rail | :262 DECORATION | SHAPE, POWERED | NORMAL | no | isStraight=true (PoweredRailBlock.java:18) |
| T_ARAIL | activator_rail | :1005 DECORATION (PoweredRailBlock) | SHAPE, POWERED | NORMAL | no | same class as powered rail [V]; minecart effect not in this scope |
| T_DRAIL | detector_rail | :265 DECORATION | SHAPE, POWERED | NORMAL | no (signal source) | onPlace argument (table 1) |
| T_TNT | tnt | :390 EXPLOSIVE | none | NORMAL | no | none |
| T_OBSID | obsidian | :393 STONE | none | NORMAL (C says IMMOVEABLE: wrong label, same outcome) | yes | pushReaction label only |
| T_CORAL | dead_tube_coral_fan | :1841 STONE, noCollision | WATERLOGGED (default TRUE, BaseCoralPlantTypeBlock.java:24-26) | NORMAL | no | default WATERLOGGED=true (Must-change 9) |
| T_LEAVES | oak_leaves | :184 LEAVES | DISTANCE (1..7), PERSISTENT | DESTROY (destroyOnPush, Material.java:79) | no | random tick decay not in C (Must-change 12) |

## 3. Shape and update call details checked

- Block.updateNeighbourShapes applies updateOrDestroy with the same flags (Block.java:194-205, 229-239).
- updateIndirectNeighbourShapes is an empty method (Block.java:242-243). The only override is RedStoneWireBlock
  (not in the model). So the 1.15 indirect calls in setBlock and moveBlocks are no-ops for this model. [V]
- Flag 64 (moved) and flag 2 pass through shape updates. Flag 32 is also passed (1.15 `flags & -2`, Level.java:209);
  the C clears 32 (clr(flags,33)). Only matters if a caller passes 32; none of the model call sites does.

## 4. Must change in C (ordered by importance)

1. Neighbour updates: replace the 26.3 queue (addAndRun, runUpdates, innerRun, runNext) with 1.15 immediate
   depth-first recursion: updateNeighborsAt -> neighborChanged (order W,E,D,U,N,S, moved=false) -> setBlock
   inside a handler recurses at once. Shape updates also run at once (Block.java:194-205, Level.java:263-326).
   Keep only a large fuel guard (no semantic cap in 1.15).
2. Removal hook gating: call the onRemove equivalent (affectRemoval) for EVERY state change, before onPlace and
   before the blockUpdated/shape steps (LevelChunk.java:287-307; Level.java:201-212). Keep block-identity checks
   where 1.15 has them: piston head (PistonHeadBlock.java:116), moving piston (MovingPistonBlock.java:54),
   observer (ObserverBlock.java:105). The rail hook has NO identity check (BaseRailBlock.java:122-133), so a
   same-type rail state change (e.g. PoweredRail setBlock POWERED, PoweredRailBlock.java:147) does the
   neighbour updates. Then moveBlocks' explicit affectRemoval calls must go (they run inside setBlock now).
3. Piston head rules: canSurvive = base block is PISTON, STICKY_PISTON or MOVING_PISTON (PistonHeadBlock.java:137-141).
   Replace fittingBase/headSurvives. onRemove removes the base if it is PISTON/STICKY and EXTENDED, facing and
   stickiness not checked (PistonHeadBlock.java:117-124), via dropResources + removeBlock(base,false) (flags 3).
4. Cobblestone wall: rewrite state and updateShape. State: UP, NORTH, EAST, SOUTH, WEST booleans, WATERLOGGED
   (no low/tall, no topUpdate). Horizontal dir d: side = connectsTo(neighbour, isFaceSturdy(neighbour, pos, opp d),
   opp d) (WallBlock.java:120-158). DOWN: unchanged. UP: UP = corner test || !isEmptyBlock(pos.above())
   (WallBlock.java:152-158). connectsTo = (!isExceptionForConnection && sturdy) || WALLS tag || fence gate on the
   same axis (WallBlock.java:60-66). Port the exception list from WallBlock.isExceptionForConnection [H, not read].
5. moveBlocks ordering and states (PistonBaseBlock.java:293-397):
   (a) destroy loop: setBlock(dest, AIR, 18) with onRemove inside, in order nd-1..0 (C order SAME), then push loop
       setBlock(dest, MOVING, 68) + BE, head MOVING 68 + head BE, then clear setBlock(pos, AIR, 82) in HashMap order.
       The removal side effects happen at those setBlock calls, not after the shape updates.
   (b) update quirk: 1.15 builds var21 = [push states in order 0..np-1, destroy states 0..nd-1]. The destroy
       neighbour updates then read var21 from index 0 (var20 starts at 0, PistonBaseBlock.java:379-384):
       destroy update k (k=0..nd-1, destroy index nd-1-k) gets Block = var21[k]. The push updates read from index nd
       (PistonBaseBlock.java:386-390): push update k' (push index np-1-k') gets Block = var21[nd+k']. The Block argument
       is only used by rails (RailBlock.updateState, RailBlock.java:22) and passed on by the piston head. So a rail
       next to a moved piston may see the wrong source block. Replicate the index mapping exactly.
   (c) shape updates after the clear: updateNeighbourShapes(AIR, pos, 2) in HashMap order (SAME).
6. Piston retract (triggerEvent, PistonBaseBlock.java:190-203): place MOVING with setBlock(pos, MOVING, 3), not 276.
   Flag 3 runs blockUpdated with the OLD block type (updateNeighborsAt(pos, btype(old piston)) at :196-203), then
   the shape updates. C now calls updateNeighborsAt(p, T_MOVING) instead; that is wrong (block argument and presence).
7. canSupportRigid (rails): return false when the block is in BlockTags.LEAVES (Block.java:376-384). C's sturdyRigid
   accepts leaves (full collision).
8. Detector rail onPlace: run checkPressed on the ORIGINAL state (before updateDir), not the post-updateDir state
   (DetectorRailBlock.java:122-127; BaseRailBlock.java:51-53 keeps the update in a local). Note updateDir's
   setBlock(3) inside RailState still happens first (RailState.java:208, :336).
9. Dead tube coral fan state: 1.15 default WATERLOGGED=true (BaseCoralPlantTypeBlock.java:24-26). If the oracle
   builds coral with defaultBlockState(), updateShape also schedules liquid ticks (BaseCoralPlantTypeBlock.java:62-66).
   Either model that (C has no liquid ticks) or pin WATERLOGGED=false in the model and in the oracle.
10. Pushreaction categories: use 1.15 values (NORMAL, DESTROY, BLOCK, PUSH_ONLY). Obsidian -> NORMAL with the explicit
    isPushable obsidian test kept (PistonBaseBlock.java:256-258). Anvil BLOCK (Material.java:86), leaves DESTROY
    (Material.java:79), glazed PUSH_ONLY (GlazedTerracottaBlock.java:24-26), rails NORMAL (BaseRailBlock.java:117-119).
    Outcomes do not change for obsidian, but the label must match.
11. Note block updateShape: recompute the instrument only for DOWN (NoteBlock.java:40-44).
12. Oak leaves random tick (LeavesBlock.java:33-38: decay when DISTANCE==7 and !PERSISTENT) is absent in C. Decide
    whether the oracle runs random ticks (randomTickSpeed) and document it. Blocks.java:184-186 declares randomTicks.
13. Falling tick: add `y >= 0` to the fall test (FallingBlock.java:34) if the box can reach y < 0.
14. Keep flag 32 in shape updates (Level.java:209). Minor.
15. Verify hmIterOrder against a HashMap (capacity 16, resize at 12, hash (y + z*31)*31 + x; core/Vec3i.java:44-46).
16. Verify [H] items: slime/honey/slab/gate/trapdoor collision shapes for the conductor column (table 2).
