/* umengine.h: THE ENGINE. Line-by-line C transcription of the Lean model (ai/lean/UM/{Basic,Block,State,Resolver,
   HashOrder,Engine,Tick}.lean): block states, flat state St, resolver, hash order, fuelled engine, serverTick.
   UNTRUSTED speed prototype (umbrute / umtest stay the ground truth, see ../README.md LIMITATIONS).

   The body below the marker line is a VERBATIM copy of lines 20-908 of the locked ../umflat.c (the validated
   build); check_split.sh fails if they differ. Optimise here, then re-validate (pinhole runs + check_cases.py).
   Problem-independent: no driver, no outcome logic (that is umrun.h), no enumeration (that is drv_*.c).
   Box size: -DBX/-DBY/-DBZ (default 16 x 256 x 16 = pin-hole column), margin MG = 6 cells, capacities MAX*.

   Extra code 254 (not in Lean): the fixed box/arrays overflowed. Any setOos -> longjmp(s->jb, 253). */
#ifndef UMENGINE_H
#define UMENGINE_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <time.h>
/* ===== verbatim umflat.c 20-908 ===== */
/* ------------------------------------------------------------------ Basic */
/* @java [Direction:35-40] Direction enum order D,U,N,S,W,E (Lean Basic.lean:7) */
/* @java [Direction:35-40] get3DDataValue = the enum value (Lean Basic.lean:27) */
enum { D_DOWN, D_UP, D_NORTH, D_SOUTH, D_WEST, D_EAST };

static const int AXIS[6] = {1, 1, 2, 2, 0, 0};                 /* x=0 y=1 z=2 */
/* @java [NeighborUpdater:18] NeighborUpdater.UPDATE_ORDER (Lean Basic.lean:41) */
static const uint8_t UPDATE_ORDER[6] = {D_WEST, D_EAST, D_DOWN, D_UP, D_NORTH, D_SOUTH};
/* @java [BlockBehaviour:85-87] BlockBehaviour.UPDATE_SHAPE_ORDER (Lean Basic.lean:44) */
static const uint8_t SHAPE_ORDER[6] = {D_WEST, D_EAST, D_NORTH, D_SOUTH, D_DOWN, D_UP};
/* @ref Lean: Basic.lean:16 opp | Java: no ref in Lean */
static inline int opp(int d) { return d ^ 1; }

typedef struct { int32_t x, y, z; } P3;   /* absolute block position (BlockPos) */
/* Inside the engine a position is its index in the box grid: x fastest, then z, then y. relative(d, k) = p + k*OFF[d].
   Safe because every written cell keeps a margin of MG cells to the box faces (checked in cmut, else code 254) and the
   engine never reads farther than 3 cells from a written/initial cell (a push line only continues through non-air). */
typedef int32_t Pos;
#ifndef BX
#define BX 16     /* box size in x (cells [ox, ox + BX)) */
#endif
#ifndef BY
#define BY 256    /* in y: [oy, oy + BY) */
#endif
#ifndef BZ
#define BZ 16     /* in z: [oz, oz + BZ) */
#endif
#define MG 6
#define NCELL ((long)BX * BY * BZ)
/* @java [Direction:35-40] (dx, dy, dz) as box-index offsets (Lean Basic.lean:19) */
static const int32_t OFF[6] = {-(BX * BZ), BX * BZ, -BX, BX, -1, 1};
/* @ref Lean: Basic.lean:57 rel | Java: no ref in Lean */
static inline Pos rel(Pos p, int d, int k) { return p + k * OFF[d]; }
/* @ref C-only [H]: position equality; grid indices of one box are equal iff the BlockPos are equal (box origin fixed for a run) */
static inline int peq(Pos a, Pos b) { return a == b; }

/* ------------------------------------------------------------------ Block: BS packed in a uint32 (equality = ==) */
enum { T_AIR, T_SAND, T_GLASS, T_TERRA, T_RSB, T_SLIME, T_HONEY, T_OBS, T_NOTE, T_LAMP, T_PISTON, T_HEAD, T_MOVING,
       T_TRAP, T_STICKY /* BType only */,
       /* Core_extended: sand, anvil, oak slab, oak fence gate, cobblestone wall, rail, powered / activator / detector rail */
       T_FSAND, T_ANVIL, T_SLAB, T_GATE, T_WALL, T_RAIL, T_PRAIL, T_ARAIL, T_DRAIL,
       /* Core_tnt: tnt, obsidian, dead tube coral fan, oak leaves */
       T_TNT, T_OBSID, T_CORAL, T_LEAVES, NTYPES };
/* @java [NoteBlockInstrument:9-35] NoteBlockInstrument (Lean Block.lean:9) */
enum { I_HARP, I_BASEDRUM, I_HAT, I_BASS, I_SNARE };
typedef uint32_t BS;
/* layout: type 5 | facing 3 | b1 | b2 | b3 | (bit 11 free) | x 9 (note: instrument 3 + note 5; wall: 4 sides x 2 bits;
   rail: shape; slab: type) */
#define TY(b) ((b) & 31u)
#define FA(b) (((b) >> 5) & 7u)
#define B1(b) (((b) >> 8) & 1u)
#define B2(b) (((b) >> 9) & 1u)
#define B3(b) (((b) >> 10) & 1u)
#define XV(b) (((b) >> 12) & 511u)
#define INS(b) (XV(b) & 7u)
#define NOTEV(b) ((XV(b) >> 3) & 31u)
/* @ref C-only [H]: packs a block state in 32 bits (type 4 | facing 3 | three booleans | instrument 2 | note 5); injective on the model's states, so BS == BS is BlockState equality */
static inline BS mk(int t, int f, int b1, int b2, int b3) { return (BS)t | (BS)f << 5 | (BS)b1 << 8 | (BS)b2 << 9 | (BS)b3 << 10; }
/* @ref C-only [H]: packs a block state with the 9-bit extra field (note: instrument + note; wall sides; rail shape; slab type) */
static inline BS mkx(int t, int f, int b1, int b2, int b3, int x) { return mk(t, f, b1, b2, b3) | (BS)x << 12; }
#define AIR ((BS)T_AIR)
#define RSB ((BS)T_RSB)
/* @ref C-only [H]: packed observer[facing, powered] */
/* @java [ObserverBlock:24-27] observer state (facing, powered) (Lean Block.lean:37) */
static inline BS OBS(int f, int pw) { return mk(T_OBS, f, pw, 0, 0); }
/* @ref C-only [H]: packed note_block[instrument, note, powered] */
/* @java [NoteBlock:42-45] note block state (instrument, note, powered) (Lean Block.lean:38) */
static inline BS NOTE(int i, int k, int pw) { return mkx(T_NOTE, 0, pw, 0, 0, i | k << 3); }
/* @ref C-only [H]: packed redstone_lamp[lit] */
/* @java [RedstoneLampBlock:18-21] lamp state (lit) (Lean Block.lean:39) */
static inline BS LAMP(int lit) { return mk(T_LAMP, 0, lit, 0, 0); }
/* @ref C-only [H]: packed piston / sticky_piston[facing, extended] */
/* @java [PistonBaseBlock:44,370-372] piston / sticky piston state (FACING, EXTENDED; sticky = STICKY_PISTON block) (Lean Block.lean:40) */
static inline BS PISTON(int sticky, int f, int ext) { return mk(T_PISTON, f, ext, sticky, 0); }
/* @ref C-only [H]: packed piston_head[facing, short, type] */
/* @java [PistonHeadBlock:35-36,131-133] piston head state (FACING, TYPE, SHORT) (Lean Block.lean:41) */
static inline BS HEAD(int sticky, int f, int sh) { return mk(T_HEAD, f, sh, sticky, 0); }
/* @ref C-only [H]: packed moving_piston[facing, type] */
/* @java [MovingPistonBlock:38-39,130-132] moving piston state (FACING, TYPE) (Lean Block.lean:42) */
static inline BS MOVING(int sticky, int f) { return mk(T_MOVING, f, 0, sticky, 0); }
/* @ref C-only [H]: packed iron_trapdoor[facing, half, open, powered] */
/* @java [TrapDoorBlock:39-42,155-157] iron trapdoor state (FACING, HALF, OPEN, POWERED; no WATERLOGGED) (Lean Block.lean:43) */
static inline BS TRAP(int f, int top, int open, int pw) { return mk(T_TRAP, f, pw, top, open); }
/* @java [Blocks:297-301] SAND registration (instrument SNARE) (direct) */
#define FSAND ((BS)T_FSAND)
/* @ref C-only [H]: packed anvil[facing] */
/* @java [Blocks:2912-2921] ANVIL registration (pushReaction IMMOVEABLE) (direct) */
static inline BS ANVIL(int f) { return mk(T_ANVIL, f, 0, 0, 0); }
enum { SL_BOTTOM, SL_TOP, SL_DOUBLE };
/* @ref C-only [H]: packed oak_slab[type] (waterlogged always false, C5) */
/* @java [Blocks:3237] OAK_SLAB = registerSlab(OAK_PLANKS): legacy copy, instrument BASS (direct) */
static inline BS SLAB(int t) { return mkx(T_SLAB, 0, 0, 0, 0, t); }
/* @ref C-only [H]: packed oak_fence_gate[facing, in_wall, open, powered] */
/* @java [Blocks:2565-2574] OAK_FENCE_GATE registration (instrument BASS) (direct) */
static inline BS GATE(int f, int open, int pw, int inWall) { return mk(T_GATE, f, pw, open, inWall); }   /* b1 powered, b2 open, b3 in_wall */
enum { WS_NONE, WS_LOW, WS_TALL };
/* @ref C-only [H]: packed cobblestone_wall[up, north, east, south, west] */
/* @java [Blocks:2784] COBBLESTONE_WALL = registerWall(COBBLESTONE): legacy copy, instrument BASEDRUM (direct) */
static inline BS WALL(int up, int n, int e, int s, int w) { return mkx(T_WALL, 0, up, 0, 0, n | e << 2 | s << 4 | w << 6); }
/* @ref Java: [WallBlock:33-40] (no Lean model: linked directly) */
static inline int wallSide(BS b, int d) {   /* d = D_NORTH / D_EAST / D_SOUTH / D_WEST */
  int k = d == D_NORTH ? 0 : d == D_EAST ? 2 : d == D_SOUTH ? 4 : 6; return (int)(XV(b) >> k) & 3; }
/* RailShape order [RailShape]: NORTH_SOUTH, EAST_WEST, ASCENDING_EAST/WEST/NORTH/SOUTH, SOUTH_EAST, SOUTH_WEST, NORTH_WEST, NORTH_EAST */
/* @java [RailShape:6-15] RailShape values in order (direct) */
enum { RS_NS, RS_EW, RS_AE, RS_AW, RS_AN, RS_AS, RS_SE, RS_SW, RS_NW, RS_NE };
/* @ref C-only [H]: packed rail / powered / activator / detector rail [shape (, powered)] */
/* @java [Blocks:1509-1511] RAIL registration (noCollision) (direct) */
/* @java [Blocks:738-743] POWERED_RAIL, DETECTOR_RAIL registrations (noCollision) (direct) */
/* @java [Blocks:3004-3006] ACTIVATOR_RAIL registration (noCollision) (direct) */
static inline BS RAILB(int t, int shape, int pw) { return mkx(t, 0, pw, 0, 0, shape); }   /* t = T_RAIL / T_PRAIL / T_ARAIL / T_DRAIL */
/* @ref Java: [BaseRailBlock:36-38] (no Lean model: linked directly) */
static inline int isRailT(int t) { return t == T_RAIL || t == T_PRAIL || t == T_ARAIL || t == T_DRAIL; }
/* @ref Java: [RailBlock:14] (no Lean model: linked directly) */
static inline int railShape(BS b) { return (int)XV(b); }
/* @ref Java: [RailBlock:14] (no Lean model: linked directly) */
static inline BS withRailShape(BS b, int sh) { return (b & ~((BS)511 << 12)) | (BS)sh << 12; }
/* @ref Java: [RailShape:6-15] (no Lean model: linked directly) */
static inline int isSlope(int sh) { return sh >= RS_AE && sh <= RS_AS; }
/* Core_tnt blocks. TNT: unstable=false only (unstable only matters for player breaking); dead coral fan / leaves: waterlogged=false (C5) */
/* @java [Blocks:1118-1122] TNT registration (instabreak, isRedstoneConductor never) (direct) */
#define TNTB ((BS)T_TNT)
/* @java [Blocks:1271-1279] OBSIDIAN registration (pushReaction IMMOVEABLE, instrument BASEDRUM, strength 50 / 1200) (direct) */
#define OBSIDIAN ((BS)T_OBSID)
/* @java [Blocks:4020-4030] DEAD_TUBE_CORAL_FAN registration (noCollision, instabreak, BASEDRUM; push reaction default PUSH_PULL) (direct) */
#define CORAL ((BS)T_CORAL)
/* @ref Java: [LeavesBlock:30-42] (no Lean model: linked directly) */
static inline BS LEAVES(int dist, int persistent) { return mkx(T_LEAVES, 0, persistent, 0, 0, dist); }
/* @ref Java: [LeavesBlock:30-42] (no Lean model: linked directly) */
static inline int leavesDist(BS b) { return (int)XV(b); }

/* @ref Lean: Block.lean:48 btype | Java: no ref in Lean */
static inline int btype(BS b) { return TY(b) == T_PISTON && B2(b) ? T_STICKY : (int)TY(b); }
/* @ref Lean: Block.lean:56 isAir | Java: [Blocks:66,4249-4251] */
static inline int isAirB(BS b) { return b == AIR; }
/* @ref Lean: Block.lean:76 hasBE | Java: no ref in Lean */
static inline int hasBE(BS b) { return TY(b) == T_MOVING; }
/* @ref Lean: Block.lean:84 conductor | Java: [BlockBehaviour:1022-1030] [BlockBehaviour:1030] [Blocks:675] [Blocks:2973] [Blocks:3762] [Blocks:5665] [Blocks:891-902] [HoneyBlock:29,40] */
static inline int conductor(BS b) { int t = TY(b); return t == T_SAND || t == T_TERRA || t == T_SLIME || t == T_NOTE || t == T_LAMP
  || t == T_FSAND || (t == T_SLAB && XV(b) == SL_DOUBLE) || t == T_OBSID; }   /* Core_tnt: obsidian full cube; TNT and leaves isRedstoneConductor(never) [Blocks:1121,5647]; coral fan not a full cube */   /* default rule: collision shape = full block [BlockBehaviour:1030] */
/* @ref Lean: Block.lean:90 signal | Java: per statement below */
static inline int signalB(BS b, int d) {
  /* @java [ObserverBlock:108-111] getSignal: observer (Lean Block.lean:88) */
  if (TY(b) == T_OBS) return B1(b) && (int)FA(b) == d ? 15 : 0;
  /* @java [DetectorRailBlock:44-46] DetectorRailBlock.ownSignal (direct) */
  if (TY(b) == T_DRAIL) return B1(b) ? 15 : 0;   /* DetectorRailBlock.ownSignal */
  /* @java [PoweredBlock:19-21] redstone block = ownSignal 15 (Lean Block.lean:88) */
  /* @java [BlockBehaviour:367-369] redstone block = ownSignal 15 (Lean Block.lean:88) */
  return TY(b) == T_RSB ? 15 : 0;
}
/* @ref Lean: Block.lean:97 directSignal | Java: [ObserverBlock:103-106] [BlockBehaviour:380-382] */
static inline int directSignalB(BS b, int d) {
  /* @java [DetectorRailBlock:67-73] DetectorRailBlock.getDirectSignal (direct) */
  if (TY(b) == T_DRAIL) return B1(b) && d == D_UP ? 15 : 0;   /* DetectorRailBlock.getDirectSignal */
  return TY(b) == T_OBS && B1(b) && (int)FA(b) == d ? 15 : 0; }
/* isSignalSource of a BLOCK (default state), read by RailBlock.updateState: redstone block, observer, detector rail */
/* @ref Java: [DetectorRailBlock:39-41] (no Lean model: linked directly) */
static inline int signalSourceT(int t) { return t == T_RSB || t == T_OBS || t == T_DRAIL; }
/* @ref Lean: Block.lean:104 instrument | Java: [BlockBehaviour:1022-1030] */
static inline int instrument(BS b) {
  /* @java [Blocks:670] glass HAT (Lean Block.lean:102) */
  /* @java [Blocks:698] sandstone BASEDRUM (Lean Block.lean:102) */
  /* @java [Blocks:3759] observer BASEDRUM (Lean Block.lean:103) */
  /* @java [Blocks:3777] glazed terracotta BASEDRUM (Lean Block.lean:103) */
  switch (TY(b)) { case T_GLASS: return I_HAT; case T_SAND: case T_OBS: case T_TERRA: return I_BASEDRUM;
                   /* @java [Blocks:711] note block BASS (Lean Block.lean:102) */
                   /* @java [Blocks:297-301] SAND registration (instrument SNARE) (direct) */
                   /* @java [Blocks:2784] COBBLESTONE_WALL = registerWall(COBBLESTONE): legacy copy, instrument BASEDRUM (direct) */
                   case T_NOTE: return I_BASS; case T_FSAND: return I_SNARE; case T_WALL: return I_BASEDRUM;
                   /* @java [Blocks:1271-1279] OBSIDIAN registration (pushReaction IMMOVEABLE, instrument BASEDRUM, strength 50 / 1200) (direct) */
                   case T_OBSID: case T_CORAL: return I_BASEDRUM;
                   /* @java [BlockBehaviour:1024] default HARP (Lean Block.lean:101) */
                   /* @java [Blocks:3237] OAK_SLAB = registerSlab(OAK_PLANKS): legacy copy, instrument BASS (direct) */
                   case T_GATE: case T_SLAB: return I_BASS; default: return I_HARP; }
}
/* @ref Lean: Block.lean:111 facing | Java: no ref in Lean */
static inline int facing(BS b) {
  int t = TY(b);
  return (t == T_PISTON || t == T_HEAD || t == T_MOVING || t == T_OBS || t == T_TERRA) ? (int)FA(b) : D_NORTH;
}
enum { PR_PUSHPULL, PR_PUSH, PR_IMMOVEABLE, PR_POPPED };   /* 26.3 PushReaction names: POPPED = the old DESTROY */
/* @ref Lean: Block.lean:65 pushReaction | Java: [BlockBehaviour:1022-1030] */
static inline int pushReaction(BS b) {
  int t = TY(b);
  /* @java [BlockBehaviour:1022] getPistonPushReaction: default PUSH_PULL (Lean Block.lean:63) */
  /* @java [Blocks:5661-5668] pistons IMMOVEABLE (Lean Block.lean:64) */
  /* @java [Blocks:869-873] head IMMOVEABLE (Lean Block.lean:64) */
  /* @java [Blocks:3780] glazed terracotta PUSH (Lean Block.lean:64) */
  /* @java [Blocks:2912-2921] ANVIL registration (pushReaction IMMOVEABLE) (direct) */
  /* @java [Blocks:1271-1279] OBSIDIAN registration (pushReaction IMMOVEABLE, instrument BASEDRUM, strength 50 / 1200) (direct) */
  /* @java [Blocks:5636-5647] leavesProperties: pushReaction POPPED, isRedstoneConductor never (direct) */
  return (t == T_PISTON || t == T_HEAD || t == T_ANVIL || t == T_OBSID) ? PR_IMMOVEABLE : t == T_TERRA ? PR_PUSH : t == T_LEAVES ? PR_POPPED : PR_PUSHPULL;
}
/* @ref Lean: Resolver.lean:12 isSticky | Java: [PistonStructureResolver:64-66] */
static inline int isStickyB(BS b) { return TY(b) == T_SLIME || TY(b) == T_HONEY; }
/* @ref Lean: Resolver.lean:17 canStick | Java: [PistonStructureResolver:68-74] */
static inline int canStick(BS a, BS b) {
  if (TY(a) == T_HONEY && TY(b) == T_SLIME) return 0;
  if (TY(a) == T_SLIME && TY(b) == T_HONEY) return 0;
  return isStickyB(a) || isStickyB(b);
}

/* ------------------------------------------------------------------ State */
#define MAXTK 256
#define MAXEV 256
#define MAXUP 2048
#ifndef MAXBE
#define MAXBE (1 << 15)
#endif
#define MAXL 64

/* @java [PistonMovingBlockEntity:38-65] PistonMovingBlockEntity (Lean State.lean:8) */
typedef struct { Pos pos; BS cached, moved; uint8_t dir, extending, source, progress, progressO, removed, hasLevel; int64_t lastTicked; } BE;
/* @java [ScheduledTick:8] ScheduledTick record (type, pos, triggerTick, subTickOrder) (Lean State.lean:24) */
/* @java [TickPriority:9] priority NORMAL = 0 for every tick here (not stored) (Lean State.lean:24) */
typedef struct { Pos pos; uint8_t type; int64_t trigger; int32_t sub; } STick;   /* prio = 0 always */
/* @java [BlockEventData:6] BlockEventData record (pos, block, paramA, paramB), value equality (Lean State.lean:33) */
typedef struct { Pos pos; uint8_t type, b0, b1; } BEvent;
/* @java [CollectingNeighborUpdater:114-215] CollectingNeighborUpdater entries (Lean State.lean:41, 15 lines) */
enum { U_SIMPLE, U_MULTI, U_SHAPE, U_FULL };
/* Queue entry, 16 bytes: p = position (grid index); w = kind:2 | a:5 | skip:3 | next:3 | flags:10; st = state; lim = limit.
   simple: a = source BType. multi: a = source BType, remaining directions = UPDATE_ORDER[next..] without `skip`
   (7 = none). shape: a = direction, st = neighbourState (the changed block's state when the update was queued: walls and
   fence gates read it [CollectingNeighborUpdater ShapeUpdate]); neighbourPos = p + a is not stored.
   full (FullNeighborUpdate, queued by Level.neighborChanged(state, ...): rails): a = source BType, st = the state to
   update with (not re-read), skip = movedByPiston.
   Limits (checked in uShape, else code 254): flags < 1024 (all ten Block flags), 0 <= limit < 1024 (MC starts at 512). */
typedef struct { Pos p; uint32_t w; BS st; uint32_t lim; } Upd;
#define UK(u) ((u).w & 3u)
#define UA(u) (((u).w >> 2) & 31u)
#define USKIP(u) (((u).w >> 7) & 7u)
#define UNEXT(u) (((u).w >> 10) & 7u)
#define UFLAGS(u) ((int)(((u).w >> 13) & 1023u))
#define ULIMIT(u) ((int)(u).lim)
typedef struct { BS bs; int32_t be, tk; } Cell;   /* world, beMap, tickerAt (-1 = none) */

/* Core_entities: entities (see ument.h). AABB as in umvox.h (minX minY minZ / maxX maxY maxZ). */
#ifndef UM_AABB_DEFINED
#define UM_AABB_DEFINED
typedef struct { double lo[3], hi[3]; } AABB;
#endif
#ifndef MAXENT
#define MAXENT 128      /* live + removed-this-tick entities; more -> 254 */
#endif
#define MAXMV 100       /* Entity.movementThisTick capacity (merge of the first two beyond it) [Entity:960-969] */
enum { ET_NONE, ET_FALLING, ET_MINECART, ET_CHEST_MC, ET_HOPPER_MC, ET_FURNACE_MC, ET_TNT };   /* Core_tnt: ET_TNT = PrimedTnt */   /* minecarts: SPEC_minecarts.md */
#define MC_SLOTS 27     /* largest minecart container (chest) [MinecartChest:40-42] */
/* @java [Entity:4271-4279] Entity.Movement(from, to, axisDependentOriginalMovement) (direct) */
typedef struct { double f[3], t[3], o[3]; uint8_t hasO; } EMove;
typedef struct {
  /* @java [Entity:217-310] Entity fields that matter (+ minecart fields) (direct) */
  int32_t id; uint8_t type, removed, added;
  uint8_t onGround, hColl, vColl, vCollBelow, noBlocks, hasSup;   /* onGroundNoBlocks, mainSupportingBlockPos.isPresent */
  /* @java [FallingBlockEntity:67-75] FallingBlockEntity fields (direct) */
  uint8_t hurt, cancelDrop;                                        /* FallingBlockEntity.hurtEntities, cancelDrop */
  BS bs;                                                           /* FallingBlockEntity.blockState */
  int32_t time, tickCount, fdMax; float fdPer;                     /* time, tickCount, fallDamageMax, fallDamagePerDistance */
  double p[3], v[3], old[3], fallDistance, pd[3];                  /* position, deltaMovement, xOld.., fallDistance, pistonDeltas */
  int64_t pdTime, seq;                                             /* pistonDeltasGameTime; order of entry into its entity section */
  AABB bb; int32_t bp[3], sup[3], sec[3];                          /* bb, blockPosition, mainSupportingBlockPos, section */
  /* minecarts [AbstractMinecart:62-63; MinecartHopper:25-26; MinecartFurnace:31-32; AbstractMinecartContainer:26]: yRot (yRotO is
     re-set by commonTick before every read), flipped, onRails (written, never read by the old behaviour), hopper enabled,
     furnace fuel + push, container slots (item kind index into ument.h ITEMS, 0 = empty; count) */
  /* @java [AbstractMinecart:62-63] minecart fields (flipped, onRails; hopper enabled, furnace fuel / push, container slots) (direct) */
  float yRot, yRotO; uint8_t flipped, onRails, enabled, consumed;
  int32_t fuel; double push[3];
  /* @java [PrimedTnt:35-37] PrimedTnt DATA_FUSE_ID / DEFAULT_FUSE_TIME 80 (direct) */
  int32_t fuse;
  uint8_t invKind[MC_SLOTS], invCnt[MC_SLOTS];
  int nmv; EMove mv[MAXMV];                                        /* movementThisTick */
} Ent;

typedef struct {
  Cell cell[NCELL];
  uint8_t touched[NCELL];
  int32_t tlist[NCELL]; int ntl;
  int32_t ox, oy, oz;
  int64_t gameTime; int32_t subTick;
  STick ticks[MAXTK]; int nticks;
  BEvent ev[MAXEV]; int nev;
  int handling;
  BE bes[MAXBE]; int nbes;
  int32_t wr[MAXBE]; int nwr;
  int32_t tickers[MAXBE]; int ntickers;
  int32_t pendingT[MAXBE]; int npend;
  int tickingBE;
  Upd stack[MAXUP]; int nstack;     /* top = stack[nstack-1] */
  Upd added[MAXUP]; int nadded;
  int64_t upCount;
  Ent ents[MAXENT]; int nent, nlive;   /* creation (= EntityTickList insertion) order; removed ones compacted after the tick */
  int32_t entIds; int64_t entSeq;      /* entity id counter, section-entry counter */
  int noclip;                          /* PistonMovingBlockEntity.NOCLIP: direction or -1 (null) */
  int entFuel;                         /* engine fuel for block updates caused inside entity code (detector rails) */
  jmp_buf jb;
} St;

#define OOS(s) longjmp((s)->jb, 253)
#define OVF(s) longjmp((s)->jb, 254)


/* @ref C-only [H]: grid index -> absolute BlockPos (x fastest, then z, then y, from the box origin) */
static inline P3 toP3(St *s, Pos i) { P3 q = {i % BX + s->ox, i / (BX * BZ) + s->oy, (i / BX) % BZ + s->oz}; return q; }
/* @ref C-only [H]: true iff the cell is at least MG = 6 cells from every box face; the engine reads at most 3 cells beyond a written cell, so every cell it reads outside the inner region is AIR, as in the empty world around the machine */
static inline int inner(Pos i) {   /* at least MG cells from every box face */
  int x = i % BX, z = (i / BX) % BZ, y = i / (BX * BZ);
  return x >= MG && x < BX - MG && z >= MG && z < BZ - MG && y >= MG && y < BY - MG;
}
/* @ref C-only [H]: absolute BlockPos -> grid index; a position outside the inner region stops the run with 254 (C capacity limit, not a game outcome) */
static inline Pos toIx(St *s, P3 p) {
  long x = p.x - s->ox, y = p.y - s->oy, z = p.z - s->oz;
  if (x < 0 || x >= BX || y < 0 || y >= BY || z < 0 || z >= BZ || !inner((Pos)((y * BZ + z) * BX + x))) OVF(s);
  return (Pos)((y * BZ + z) * BX + x);
}
/* @ref C-only [H]: bucket of a BlockPos key in a java.util.HashMap of capacity cap: Vec3i.hashCode, spread h ^ (h >>> 16), index mod cap (= (cap-1) & hash for the power-of-two capacities used); feeds hmIterOrder */
static inline uint32_t bucket(St *s, uint32_t cap, Pos i) {
  P3 p = toP3(s, i);
  /* @java [Vec3i:53-55] Vec3i.hashCode (Lean Basic.lean:67) */
  uint32_t h = (uint32_t)(((int64_t)p.y + (int64_t)p.z * 31) * 31 + p.x);
  return (h ^ (h >> 16)) % cap;
}
static const Cell AIRCELL = {AIR, -1, -1};
static inline const Cell *cget(St *s, Pos p) { return &s->cell[p]; }
/* @ref C-only [H]: cell access for a write; records the cell in the touched list (reset, snapshots); a write outside the inner region stops the run with 254 */
static inline Cell *cmut(St *s, Pos p) {
  int i = p;
  if (!s->touched[i] && !inner(i)) OVF(s);
  if (!s->touched[i]) { s->touched[i] = 1; s->tlist[s->ntl++] = i; }
  return &s->cell[i];
}
/* @ref Lean: State.lean:87 get | Java: [Level:353-360] */
static inline BS get(St *s, Pos p) { return cget(s, p)->bs; }

/* @ref Lean: State.lean:89 hasTick | Java: no ref in Lean */
static int hasTick(St *s, Pos p, int t) {
  for (int i = 0; i < s->nticks; i++) if (s->ticks[i].type == t && peq(s->ticks[i].pos, p)) return 1;
  return 0;
}
/* @ref Lean: State.lean:93 directSignalTo | Java: [SignalGetter:17-46] */
static int directSignalTo(St *s, Pos p) {
  int m = 0;
  /* @java [Direction:35-40] Direction.values ) (Lean Basic.lean:36) */
  for (int d = 0; d < 6; d++) { int v = directSignalB(get(s, rel(p, d, 1)), d); if (v > m) m = v; }
  return m;
}
/* @ref Lean: State.lean:97 signalAt | Java: [SignalGetter:65-69] */
static int signalAt(St *s, Pos p, int d) {
  BS st = get(s, p);
  int a = signalB(st, d);
  if (conductor(st)) { int b = directSignalTo(s, p); return a > b ? a : b; }
  return a;
}
/* @ref Lean: State.lean:101 hasSignal | Java: no ref in Lean */
static inline int hasSignal(St *s, Pos p, int d) { return signalAt(s, p, d) > 0; }
/* @ref Lean: State.lean:104 hasNeighborSignal | Java: [SignalGetter:76-88] */
static int hasNeighborSignal(St *s, Pos p) {
  /* @java [Direction:35-40] Direction.values ) (Lean Basic.lean:36) */
  for (int d = 0; d < 6; d++) if (hasSignal(s, rel(p, d, 1), d)) return 1;
  return 0;
}
/* @ref Lean: State.lean:108 pistonSignal | Java: [PistonBaseBlock:116-136] */
static int pistonSignal(St *s, Pos p, int f) {
  for (int d = 0; d < 6; d++) if (d != f && hasSignal(s, rel(p, d, 1), d)) return 1;
  if (hasSignal(s, p, D_DOWN)) return 1;
  Pos u = rel(p, D_UP, 1);
  for (int d = 0; d < 6; d++) if (d != D_DOWN && hasSignal(s, rel(u, d, 1), d)) return 1;
  return 0;
}
/* @ref Lean: State.lean:114 isPushable | Java: [PistonBaseBlock:213-255] */
static int isPushable(BS st, int dir, int allowDestroy, int conn) {
  if (isAirB(st)) return 1;
  /* @java [Blocks:5661-5668] pistons IMMOVEABLE (Lean Block.lean:64) */
  if (TY(st) == T_PISTON) return B1(st) ? 0 : !hasBE(st);
  /* @java [Blocks:891-897] destroySpeed == -1: only MOVING_PISTON  strength -1) (Lean Block.lean:70) */
  if (TY(st) == T_MOVING) return 0;                        /* unbreakable */
  /* @java [PistonBaseBlock:242-249] isPushable push reaction switch (IMMOVEABLE / POPPED / PUSH) (direct) */
  switch (pushReaction(st)) { case PR_IMMOVEABLE: return 0; case PR_POPPED: return allowDestroy; case PR_PUSH: return dir == conn; default: return !hasBE(st); }
}
/* @ref Lean: State.lean:128 fittingBase | Java: [PistonHeadBlock:57-60] */
static int fittingBase(BS head, BS base) {
  return TY(head) == T_HEAD && TY(base) == T_PISTON && B1(base) && B2(head) == B2(base) && FA(head) == FA(base);
}
/* @ref Lean: State.lean:134 headSurvives | Java: [PistonHeadBlock:99-102] */
static int headSurvives(St *s, BS head, Pos p) {
  BS base = get(s, rel(p, opp(facing(head)), 1));
  return fittingBase(head, base) || (TY(base) == T_MOVING && (int)FA(base) == facing(head));
}
/* @ref Lean: State.lean:140 noteInstrument | Java: [NoteBlock:47-56] */
static int noteInstrument(St *s, Pos p) {
  /* @java [NoteBlockInstrument:63-65] worksAboveNoteBlock = type != BASE_BLOCK (Lean Block.lean:17) */
  (void)instrument(get(s, rel(p, D_UP, 1)));   /* worksAbove is false for every instrument of the model's blocks */
  return instrument(get(s, rel(p, D_DOWN, 1)));
}

/* @java [PistonStructureResolver:12-204] UM.Resolver : PistonStructureResolver (Lean Resolver.lean:2, 133 lines) */
/* ------------------------------------------------------------------ Resolver */
typedef struct { Pos push[MAXL]; int np; Pos destroy[MAXL]; int nd; } RSt;
typedef struct { Pos pistonPos; int pistonDir, pushDir, extending; } RCtx;
enum { R_NONE = -1, R_FALSE = 0, R_TRUE = 1 };
#define RESOLVER_FUEL 4096

/* @ref Lean: Resolver.lean:39 idxOf | Java: no ref in Lean */
static int idxOf(RSt *r, Pos p) { for (int i = 0; i < r->np; i++) if (peq(r->push[i], p)) return i; return -1; }
/* @ref Lean: Resolver.lean:34 reorder | Java: [PistonStructureResolver:164-175] */
static void reorder(RSt *r, int blocksAdded, int cp) {
  int n = r->np; Pos o[MAXL]; int k = 0;
  int a = n - blocksAdded < 0 ? 0 : n - blocksAdded;
  int c = n - blocksAdded - cp; if (n - blocksAdded < 0) c = 0; if (c < 0) c = 0;
  for (int i = 0; i < cp && i < n; i++) o[k++] = r->push[i];
  for (int i = a; i < n; i++) o[k++] = r->push[i];
  for (int i = cp; i < n && i < cp + c; i++) o[k++] = r->push[i];
  if (k > MAXL) abort();
  memcpy(r->push, o, sizeof(Pos) * k); r->np = k;
}
/* returns -2 = none, -1 = some none, >= 0 = some (some blockCount) */
/* @ref Lean: Resolver.lean:48 stickyChain | Java: [PistonStructureResolver:99-113] */
static int stickyChain(St *s, RCtx *c, int size, Pos start, int k, BS ns, int blockCount) {
  for (;;) {
    if (k == 0) return -2;
    if (!isStickyB(ns)) return blockCount;
    Pos pos = rel(start, opp(c->pushDir), blockCount);
    BS ns2 = get(s, pos);
    if (isAirB(ns2) || !canStick(ns, ns2) || !isPushable(ns2, c->pushDir, 0, opp(c->pushDir)) || peq(pos, c->pistonPos))
      return blockCount;
    if (blockCount + 1 + size > 12) return -1;
    k--; ns = ns2; blockCount++;
  }
}
static int addBlockLine(St *s, RCtx *c, int n, RSt *r, Pos start, int dir);
static int forward(St *s, RCtx *c, int n, RSt *r, Pos start, int blocksAdded, int i);
static int branchLoop(St *s, RCtx *c, int n, RSt *r, int j, int last);
static int addBranching(St *s, RCtx *c, int n, RSt *r, Pos from);
static int dirLoop(St *s, RCtx *c, int n, RSt *r, Pos from, BS fs, int di);

/* @ref Lean: Resolver.lean:63 addBlockLine | Java: [PistonStructureResolver:76-162] */
static int addBlockLine(St *s, RCtx *c, int n, RSt *r, Pos start, int dir) {
  if (n == 0) return R_NONE;
  n--;
  BS ns = get(s, start);
  if (isAirB(ns)) return R_TRUE;
  if (!isPushable(ns, c->pushDir, 0, dir)) return R_TRUE;
  if (peq(start, c->pistonPos)) return R_TRUE;
  if (idxOf(r, start) >= 0) return R_TRUE;
  if (1 + r->np > 12) return R_FALSE;
  int bc = stickyChain(s, c, r->np, start, 16, ns, 1);
  if (bc == -2) return R_NONE;
  if (bc == -1) return R_FALSE;
  for (int i = bc - 1; i >= 0; i--) { if (r->np >= MAXL) OVF(s); r->push[r->np++] = rel(start, opp(c->pushDir), i); }
  return forward(s, c, n, r, start, bc, 1);
}
/* @ref Lean: Resolver.lean:81 forward | Java: [PistonStructureResolver:122-161] */
static int forward(St *s, RCtx *c, int n, RSt *r, Pos start, int blocksAdded, int i) {
  for (;;) {
    if (n == 0) return R_NONE;
    n--;
    Pos pos = rel(start, c->pushDir, i);
    int cp = idxOf(r, pos);
    /* @java [PistonStructureResolver:164-175] reorderListAtCollision (Lean Resolver.lean:33) */
    if (cp >= 0) { reorder(r, blocksAdded, cp); return branchLoop(s, c, n, r, 0, cp + blocksAdded); }
    BS ns = get(s, pos);
    if (isAirB(ns)) return R_TRUE;
    if (!isPushable(ns, c->pushDir, 1, c->pushDir) || peq(pos, c->pistonPos)) return R_FALSE;
    /* @java [PistonStructureResolver:149-152] POPPED block in the line -> toDestroy (direct) */
    if (pushReaction(ns) == PR_POPPED) { if (r->nd >= MAXL) OVF(s); r->destroy[r->nd++] = pos; return R_TRUE; }
    if (r->np >= 12) return R_FALSE;
    r->push[r->np++] = pos; blocksAdded++; i++;
  }
}
/* @ref Lean: Resolver.lean:99 branchLoop | Java: no ref in Lean */
static int branchLoop(St *s, RCtx *c, int n, RSt *r, int j, int last) {
  for (;;) {
    if (n == 0) return R_NONE;
    n--;
    if (j > last) return R_TRUE;
    if (j >= r->np) return R_NONE;
    Pos bp = r->push[j];
    if (isStickyB(get(s, bp))) { int v = addBranching(s, c, n, r, bp); if (v != R_TRUE) return v; }
    j++;
  }
}
/* @ref Lean: Resolver.lean:114 addBranching | Java: [PistonStructureResolver:177-191] */
static int addBranching(St *s, RCtx *c, int n, RSt *r, Pos from) {
  if (n == 0) return R_NONE;
  return dirLoop(s, c, n - 1, r, from, get(s, from), 0);
}
/* @ref Lean: Resolver.lean:118 dirLoop | Java: [PistonStructureResolver:177-191] */
static int dirLoop(St *s, RCtx *c, int n, RSt *r, Pos from, BS fs, int di) {
  for (;;) {
    if (n == 0) return R_NONE;
    if (di == 6) return R_TRUE;
    n--;
    /* @java [Direction:35-40] Direction.values ) (Lean Basic.lean:36) */
    int d = di;   /* Dir.values = D,U,N,S,W,E */
    if (AXIS[d] != AXIS[c->pushDir]) {
      Pos np = rel(from, d, 1);
      if (canStick(get(s, np), fs)) { int v = addBlockLine(s, c, n, r, np, d); if (v != R_TRUE) return v; }
    }
    di++;
  }
}
/* @ref Lean: Resolver.lean:134 resolveLoop | Java: [PistonStructureResolver:53-58] */
static int resolveLoop(St *s, RCtx *c, int k, RSt *r, int i) {
  for (;;) {
    if (k == 0) return R_NONE;
    k--;
    if (i >= r->np) return R_TRUE;
    Pos pos = r->push[i];
    if (isStickyB(get(s, pos))) { int v = addBranching(s, c, RESOLVER_FUEL, r, pos); if (v != R_TRUE) return v; }
    i++;
  }
}
/* @ref Lean: Resolver.lean:154 resolve | Java: [PistonStructureResolver:37-62] */
static int resolve(St *s, Pos pistonPos, int dir, int extending, RSt *r) {
  /* @java [PistonStructureResolver:23-35] Constructor (Lean Resolver.lean:149, 3 lines) */
  RCtx c = {pistonPos, dir, extending ? dir : opp(dir), extending};
  r->np = r->nd = 0;
  Pos start = extending ? rel(pistonPos, dir, 1) : rel(pistonPos, dir, 2);
  BS ns = get(s, start);
  if (!isPushable(ns, c.pushDir, 0, c.pistonDir)) {
    /* @java [PistonStructureResolver:42-44] extending into a POPPED block -> toDestroy = [startPos] (direct) */
    if (extending && pushReaction(ns) == PR_POPPED) { r->destroy[r->nd++] = start; return R_TRUE; }
    return R_FALSE;
  }
  int v = addBlockLine(s, &c, RESOLVER_FUEL, r, start, c.pushDir);
  if (v != R_TRUE) return v;
  return resolveLoop(s, &c, 64, r, 0);
}

/* ------------------------------------------------------------------ HashOrder */
/* order[] gets indices into entries; returns count, or -1 = treeify (oos) */
/* @ref Lean: HashOrder.lean:48 hmIterOrder | Java: [PistonBaseBlock:268-276,300-316,320-332] */
static int hmIterOrder(St *s, Pos *keys, int ne, Pos *removed, int nr, int *order) {
  uint32_t cap = 16, thr = 12, size = 0;
  for (int i = 0; i < ne; i++) {
    int k = 0;
    for (int j = 0; j < i; j++) if (bucket(s, cap, keys[j]) == bucket(s, cap, keys[i])) k++;
    uint32_t c1 = cap;
    if (k >= 8) { if (cap < 64) c1 = cap * 2; else return -1; }
    uint32_t thr1 = c1 == cap ? thr : thr * (c1 / cap);
    size++;
    if (size > thr1) { cap = c1 * 2; thr = thr1 * 2; } else { cap = c1; thr = thr1; }
  }
  int m = 0;
  for (int i = 0; i < ne; i++) {
    int rm = 0;
    for (int j = 0; j < nr; j++) if (peq(removed[j], keys[i])) { rm = 1; break; }
    if (!rm) order[m++] = i;
  }
  for (int a = 1; a < m; a++) {        /* stable insertion sort by bucket, index already increasing */
    int v = order[a]; uint32_t bv = bucket(s, cap, keys[v]); int b = a - 1;
    while (b >= 0 && bucket(s, cap, keys[order[b]]) > bv) { order[b + 1] = order[b]; b--; }
    order[b + 1] = v;
  }
  return m;
}

/* ------------------------------------------------------------------ ghost log (generic mode only, `LOGON`) */
static int LOGON;
static char *LB; static size_t LBn, LBcap;
/* @ref C-only [H]: appends one entry to the change log (test-case mode only, LOGON); no effect on the simulation */
static void lput(const char *t) {
  size_t k = strlen(t);
  if (LBn + k + 2 > LBcap) { LBcap = (LBn + k + 2) * 2; LB = realloc(LB, LBcap); }
  if (LBn) LB[LBn++] = ',';
  memcpy(LB + LBn, t, k); LBn += k; LB[LBn] = 0;
}
static const char *DSTR[6] = {"down", "up", "north", "south", "west", "east"};
static const char *BTSTR[NTYPES] = {"air", "sandstone", "glass", "cyan_glazed_terracotta", "redstone_block", "slime_block",
  "honey_block", "observer", "note_block", "redstone_lamp", "piston", "piston_head", "moving_piston", "iron_trapdoor",
  "sticky_piston", "sand", "anvil", "oak_slab", "oak_fence_gate", "cobblestone_wall", "rail", "powered_rail", "activator_rail",
  "detector_rail", "tnt", "obsidian", "dead_tube_coral_fan", "oak_leaves"};
static const char *ISTR[5] = {"harp", "basedrum", "hat", "bass", "snare"};
static const char *RSSTR[10] = {"north_south", "east_west", "ascending_east", "ascending_west", "ascending_north", "ascending_south",
  "south_east", "south_west", "north_west", "north_east"};
static const char *SLSTR[3] = {"bottom", "top", "double"};
static const char *WSSTR[3] = {"none", "low", "tall"};
#define TF(b) ((b) ? "true" : "false")
/* @ref C-only [H]: prints a packed state as a block-state string, e.g. piston[extended=false,facing=north] (logs, S mode); no effect on the simulation */
static void bsStr(BS b, char *o) {
  switch (TY(b)) {
  case T_TERRA: sprintf(o, "cyan_glazed_terracotta[facing=%s]", DSTR[FA(b)]); break;
  case T_OBS: sprintf(o, "observer[facing=%s,powered=%s]", DSTR[FA(b)], TF(B1(b))); break;
  case T_NOTE: sprintf(o, "note_block[instrument=%s,note=%u,powered=%s]", ISTR[INS(b)], NOTEV(b), TF(B1(b))); break;
  case T_LAMP: sprintf(o, "redstone_lamp[lit=%s]", TF(B1(b))); break;
  case T_PISTON: sprintf(o, "%s[extended=%s,facing=%s]", B2(b) ? "sticky_piston" : "piston", TF(B1(b)), DSTR[FA(b)]); break;
  case T_HEAD: sprintf(o, "piston_head[facing=%s,short=%s,type=%s]", DSTR[FA(b)], TF(B1(b)), B2(b) ? "sticky" : "normal"); break;
  case T_MOVING: sprintf(o, "moving_piston[facing=%s,type=%s]", DSTR[FA(b)], B2(b) ? "sticky" : "normal"); break;
  case T_TRAP: sprintf(o, "iron_trapdoor[facing=%s,half=%s,open=%s,powered=%s]", DSTR[FA(b)], B2(b) ? "top" : "bottom",
                       TF(B3(b)), TF(B1(b))); break;
  case T_ANVIL: sprintf(o, "anvil[facing=%s]", DSTR[FA(b)]); break;
  case T_SLAB: sprintf(o, "oak_slab[type=%s]", SLSTR[XV(b)]); break;
  case T_GATE: sprintf(o, "oak_fence_gate[facing=%s,in_wall=%s,open=%s,powered=%s]", DSTR[FA(b)], TF(B3(b)), TF(B2(b)), TF(B1(b))); break;
  case T_WALL: sprintf(o, "cobblestone_wall[east=%s,north=%s,south=%s,up=%s,west=%s]", WSSTR[wallSide(b, D_EAST)],
                       WSSTR[wallSide(b, D_NORTH)], WSSTR[wallSide(b, D_SOUTH)], TF(B1(b)), WSSTR[wallSide(b, D_WEST)]); break;
  case T_RAIL: sprintf(o, "rail[shape=%s]", RSSTR[railShape(b)]); break;
  case T_PRAIL: case T_ARAIL: case T_DRAIL:
    sprintf(o, "%s[powered=%s,shape=%s]", BTSTR[TY(b)], TF(B1(b)), RSSTR[railShape(b)]); break;
  case T_TNT: strcpy(o, "tnt[unstable=false]"); break;
  case T_LEAVES: sprintf(o, "oak_leaves[distance=%d,persistent=%s]", leavesDist(b), TF(B1(b))); break;
  default: strcpy(o, BTSTR[TY(b)]);
  }
}

/* ------------------------------------------------------------------ Engine primitives */
/* @ref Lean: Engine.lean:32 writeCell | Java: no ref in Lean */
static void writeCell(St *s, Pos p, BS v) {
  Cell *c = cmut(s, p);
  if (LOGON) { char a[96], b[96], t[256]; bsStr(c->bs, a); bsStr(v, b);
    P3 q = toP3(s, p); sprintf(t, "[\"w\",%d,%d,%d,\"%s\",\"%s\"]", q.x, q.y, q.z, a, b); lput(t); }
  c->bs = v;
}
/* @ref Lean: Engine.lean:38 scheduleTick | Java: [ScheduledTickAccess:21-23] */
static void scheduleTick(St *s, Pos p, int t, int delay) {
  /* @java [LevelChunkTicks:53-57] LevelChunkTicks.schedule (Lean Engine.lean:37) */
  int acc = !hasTick(s, p, t);
  /* @java [Level:1090-1092] subTickOrder = Level.subTickCount (Lean Engine.lean:36) */
  int sub = s->subTick++;
  if (LOGON) { char m[160]; P3 q = toP3(s, p); sprintf(m, "[\"s\",%d,%d,%d,\"%s\",%lld,0,%s]", q.x, q.y, q.z, BTSTR[t],
                                   (long long)(s->gameTime + delay), TF(acc)); lput(m); }
  /* @java [LevelChunkTicks:53-57] LevelChunkTicks.schedule (Lean Engine.lean:37, 5 lines) */
  if (acc) {
    if (s->nticks >= MAXTK) OVF(s);
    /* @java [LevelAccessor:36-38] createTick (Lean Engine.lean:35) */
    STick k = {p, (uint8_t)t, s->gameTime + delay, sub};
    s->ticks[s->nticks++] = k;
  }
}
/* @ref Lean: Engine.lean:46 blockEvent | Java: [ServerLevel:1266-1268] */
static void blockEvent(St *s, Pos p, int type, int b0, int b1) {
  int acc = 1;
  for (int i = 0; i < s->nev; i++)
    if (peq(s->ev[i].pos, p) && s->ev[i].type == type && s->ev[i].b0 == b0 && s->ev[i].b1 == b1) acc = 0;
  if (LOGON) { char m[160]; P3 q = toP3(s, p); sprintf(m, "[\"e\",%d,%d,%d,\"%s\",%d,%d,%s]", q.x, q.y, q.z, BTSTR[type], b0, b1, TF(acc)); lput(m); }
  if (!acc) return;
  if (s->nev >= MAXEV) OVF(s);
  BEvent e = {p, (uint8_t)type, (uint8_t)b0, (uint8_t)b1};
  s->ev[s->nev++] = e;
}
/* @ref Lean: Engine.lean:59 getBE | Java: [Level:691-699] */
static int getBE(St *s, Pos p) {
  /* @java [LevelChunk:371-396] LevelChunk.getBlockEntity IMMEDIATE) (Lean Engine.lean:56, 5 lines) */
  int id = cget(s, p)->be;
  /* @java [MovingPistonBlock:47-49] returns null for MOVING_PISTON (Lean Engine.lean:58) */
  if (id < 0) return -1;
  if (s->bes[id].removed) { cmut(s, p)->be = -1; return -1; }
  return id;
}
/* @ref Lean: Engine.lean:70 removeTicker | Java: [LevelChunk:506-511] */
static void removeTicker(St *s, Pos p) {
  int w = cget(s, p)->tk;
  if (w >= 0) { cmut(s, p)->tk = -1; s->wr[w] = -1; }
}
/* @ref Lean: Engine.lean:76 removeBlockEntity | Java: [Level:708-712] [LevelChunk:475-489] */
static void removeBlockEntity(St *s, Pos p) {
  int id = cget(s, p)->be;
  if (id >= 0) { cmut(s, p)->be = -1; s->bes[id].removed = 1; }
  removeTicker(s, p);
}
/* @ref Lean: Engine.lean:87 updateTicker | Java: [LevelChunk:721-741] */
static void updateTicker(St *s, int id) {
  BE *be = &s->bes[id];
  /* @java [MovingPistonBlock:63-66] MovingPistonBlock.getTicker (Lean Engine.lean:91) */
  if (TY(be->cached) == T_MOVING) {
    int w = cget(s, be->pos)->tk;
    if (w >= 0) s->wr[w] = id;
    else {
      if (s->nwr >= MAXBE) OVF(s);
      w = s->nwr; s->wr[s->nwr++] = id;
      cmut(s, be->pos)->tk = w;
      if (s->tickingBE) s->pendingT[s->npend++] = w; else s->tickers[s->ntickers++] = w;
    }
  } else removeTicker(s, be->pos);
}
/* @ref Lean: Engine.lean:103 newBE | Java: [PistonMovingBlockEntity:52-65] */
static int newBE(St *s, Pos p, BS cached, BS moved, int dir, int ext, int src) {
  if (s->nbes >= MAXBE) OVF(s);
  BE b = {p, cached, moved, (uint8_t)dir, (uint8_t)ext, (uint8_t)src, 0, 0, 0, 0, 0};
  if (LOGON) { char m[256], a[96]; bsStr(moved, a);
    sprintf(m, "[\"be\",%d,%d,%d,%d,\"%s\",\"%s\",%s,%s]", s->nbes, toP3(s, p).x, toP3(s, p).y, toP3(s, p).z, a, DSTR[dir], TF(ext), TF(src)); lput(m); }
  s->bes[s->nbes] = b;
  return s->nbes++;
}
/* @ref Lean: Engine.lean:112 setBlockEntity | Java: [Level:701-706] */
static void setBlockEntity(St *s, int id) {
  BE *be = &s->bes[id];
  BS st = get(s, be->pos);
  /* @java [LevelChunk:425-454] LevelChunk.setBlockEntity (Lean Engine.lean:110, 5 lines) */
  if (hasBE(st)) {
    be->cached = st; be->hasLevel = 1; be->removed = 0;
    int prev = cget(s, be->pos)->be;
    cmut(s, be->pos)->be = id;
    if (prev >= 0 && prev != id) s->bes[prev].removed = 1;
  }
  /* @java [LevelChunk:398-408] LevelChunk.addAndRegisterBlockEntity (Lean Engine.lean:109) */
  updateTicker(s, id);
}
/* Core_entities: exact VoxelShape layer (entity collision), see umvox.h */
#include "umvox.h"
/* ------------------------------------------------------------------ Shapes (Core_extended)
   Collision / support shapes as boxes in 1/16 block units relative to the cell; boxes may leave 0..16 (wall and fence-gate
   collision is 24 high, a moving block is offset by 8 or 16). The engine only reads FACE shapes of them:
   VoxelShape.getFaceShape = the cross-section just inside the face (y = 1e-7 for DOWN, 1 - 1e-7 for UP, same for x, z).
   Shapes given for facing NORTH (z = 0 = north face) are turned like Shapes.rotateAll / rotateHorizontal; an axis shape
   given for axis Z is turned like Shapes.rotateHorizontalAxis (the Shapes class is not in ai/src: the rotation sense is
   inferred from the blocks' base shapes; every shape used here is symmetric under the ambiguous mirror). */
typedef struct { int8_t a[3], b[3]; } Box;   /* min corner a, max corner b; axes 0 = x, 1 = y, 2 = z */
/* @ref C-only [H]: writes one box of a shape (1/16 block units) */
static int bx(Box *o, int x0, int y0, int z0, int x1, int y1, int z1) {
  Box b = {{(int8_t)x0, (int8_t)y0, (int8_t)z0}, {(int8_t)x1, (int8_t)y1, (int8_t)z1}}; *o = b; return 1; }
/* @ref C-only [H]: turns a point of a NORTH-based shape to another facing (rotateAll / rotateHorizontal sense inferred, see the Shapes comment) */
static void rotPt(int d, int x, int y, int z, int *o) {   /* NORTH-based point -> facing d */
  switch (d) {
  case D_SOUTH: o[0] = 16 - x; o[1] = y; o[2] = 16 - z; break;
  case D_EAST: o[0] = 16 - z; o[1] = y; o[2] = x; break;
  case D_WEST: o[0] = z; o[1] = y; o[2] = 16 - x; break;
  case D_UP: o[0] = x; o[1] = 16 - z; o[2] = y; break;
  case D_DOWN: o[0] = x; o[1] = z; o[2] = 16 - y; break;
  default: o[0] = x; o[1] = y; o[2] = z;
  }
}
/* @ref C-only [H]: turns boxes of a NORTH-based shape to another facing, keeping min <= max */
static void rotBoxes(Box *b, int n, int d) {
  for (int i = 0; i < n; i++) {
    int p[3], q[3]; rotPt(d, b[i].a[0], b[i].a[1], b[i].a[2], p); rotPt(d, b[i].b[0], b[i].b[1], b[i].b[2], q);
    for (int k = 0; k < 3; k++) { b[i].a[k] = (int8_t)(p[k] < q[k] ? p[k] : q[k]); b[i].b[k] = (int8_t)(p[k] < q[k] ? q[k] : p[k]); }
  }
}
static int getBE(St *s, Pos p);
/* BlockState.getCollisionShape(level, pos) */
/* @ref Java: [BlockBehaviour:321-323] (no Lean model: linked directly) */
static int collisionShape(St *s, Pos p, BS st, Box *o) {
  int n = 0;
  switch (TY(st)) {
  /* @java [Blocks:1509-1511] rails: noCollision -> empty collision (direct) */
  case T_AIR: case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL: return 0;   /* air; rails: noCollision [Blocks:738-743,1509,3004] */
  /* @java [Blocks:4020-4030] DEAD_TUBE_CORAL_FAN registration (noCollision, instabreak, BASEDRUM; push reaction default PUSH_PULL) (direct) */
  case T_CORAL: return 0;
  /* @java [HoneyBlock:40-42] HoneyBlock.getCollisionShape (direct) */
  case T_HONEY: return bx(o, 1, 0, 1, 15, 15, 15);                               /* HoneyBlock SHAPE column(14, 0, 15) */
  /* @java [PistonBaseBlock:59-61] PistonBaseBlock.getShape (direct, 3 lines) */
  case T_PISTON:                                                                  /* PistonBaseBlock.getShape */
    if (!B1(st)) return bx(o, 0, 0, 0, 16, 16, 16);
    bx(o, 0, 0, 4, 16, 16, 16); rotBoxes(o, 1, FA(st)); return 1;               /* boxZ(16, 4, 16) */
  /* @java [PistonHeadBlock:53-55] PistonHeadBlock.getShape (direct, 2 lines) */
  case T_HEAD:                                                                    /* PistonHeadBlock: platform + arm (SHORT: 16, else 20) */
    bx(o, 0, 0, 0, 16, 16, 4); bx(o + 1, 6, 6, 4, 10, 10, B1(st) ? 16 : 20); rotBoxes(o, 2, FA(st)); return 2;
  /* @java [TrapDoorBlock:61-63] TrapDoorBlock.getShape (direct, 3 lines) */
  case T_TRAP:                                                                    /* TrapDoorBlock.getShape: rotateAll(boxZ(16, 13, 16)) */
    if (B3(st)) { bx(o, 0, 0, 13, 16, 16, 16); rotBoxes(o, 1, FA(st)); return 1; }
    return B2(st) ? bx(o, 0, 13, 0, 16, 16, 16) : bx(o, 0, 0, 0, 16, 3, 16);
  /* @java [AnvilBlock:73-75] AnvilBlock.getShape (direct, 4 lines) */
  case T_ANVIL:                                                                   /* AnvilBlock SHAPES (axis of FACING) */
    bx(o, 2, 0, 2, 14, 4, 14); bx(o + 1, 4, 4, 3, 12, 5, 13); bx(o + 2, 6, 5, 4, 10, 10, 12); bx(o + 3, 3, 10, 0, 13, 16, 16);
    if (AXIS[FA(st)] == 0) rotBoxes(o, 4, D_EAST);
    return 4;
  /* @java [SlabBlock:52-58] SlabBlock.getShape (direct, 2 lines) */
  case T_SLAB:                                                                    /* SlabBlock.getShape */
    return XV(st) == SL_BOTTOM ? bx(o, 0, 0, 0, 16, 8, 16) : XV(st) == SL_TOP ? bx(o, 0, 8, 0, 16, 16, 16) : bx(o, 0, 0, 0, 16, 16, 16);
  /* @java [FenceGateBlock:95-98] FenceGateBlock.getCollisionShape (direct, 3 lines) */
  case T_GATE:                                                                    /* FenceGateBlock.getCollisionShape */
    if (B2(st)) return 0;
    return AXIS[FA(st)] == 2 ? bx(o, 0, 0, 6, 16, 24, 10) : bx(o, 6, 0, 0, 10, 24, 16);
  /* @java [WallBlock:59-63] WallBlock.makeShapes (collision: 24, 24) (direct, 5 lines) */
  case T_WALL: {                                                                  /* WallBlock collisionShapes = makeShapes(24, 24) */
    if (B1(st)) n += bx(o + n, 4, 0, 4, 12, 24, 12);
    static const uint8_t SIDES[4] = {D_NORTH, D_EAST, D_SOUTH, D_WEST};
    for (int k = 0; k < 4; k++) if (wallSide(st, SIDES[k]) != WS_NONE) { bx(o + n, 5, 0, 0, 11, 24, 11); rotBoxes(o + n, 1, SIDES[k]); n++; }
    return n; }
  /* @java [PistonMovingBlockEntity:347-375] PistonMovingBlockEntity.getCollisionShape (direct, 13 lines) */
  case T_MOVING: {                                                                /* MovingPistonBlock -> PistonMovingBlockEntity.getCollisionShape */
    /* @java [MovingPistonBlock:100-103] MovingPistonBlock.getCollisionShape (via the block entity) (direct) */
    int id = getBE(s, p);
    if (id < 0) return 0;
    BE *be = &s->bes[id];
    if (!be->extending && be->source && TY(be->moved) == T_PISTON) n = collisionShape(s, p, PISTON(B2(be->moved), FA(be->moved), 1), o);
    /* NOCLIP direction = null outside entity movement: no early return */
    BS mv = be->source ? HEAD(0, be->dir, be->extending != (be->progress == 2)) : be->moved;   /* SHORT: extending != (1 - progress < 0.25) */
    int k = collisionShape(s, p, mv, o + n);
    int off = be->extending ? ((int)be->progress - 2) * 8 : (2 - (int)be->progress) * 8;  /* getExtendedProgress * 16 */
    int ax = AXIS[be->dir], sg = OFF[be->dir] > 0 ? 1 : -1;
    for (int i = n; i < n + k; i++) { o[i].a[ax] = (int8_t)(o[i].a[ax] + sg * off); o[i].b[ax] = (int8_t)(o[i].b[ax] + sg * off); }
    return n + k; }
  default: return bx(o, 0, 0, 0, 16, 16, 16);                                     /* full cubes */
  }
}
/* getBlockSupportShape: = collision shape [BlockBehaviour:285-287] except the fence gate's SHAPE_SUPPORT */
/* @ref Java: [BlockBehaviour:285-287] (no Lean model: linked directly) */
static int supportShape(St *s, Pos p, BS st, Box *o) {
  /* @java [FenceGateBlock:89-92] FenceGateBlock.getBlockSupportShape (direct) */
  if (TY(st) == T_GATE) { if (B2(st)) return 0; return AXIS[FA(st)] == 2 ? bx(o, 0, 5, 6, 16, 24, 10) : bx(o, 6, 5, 0, 10, 24, 16); }
  /* @java [LeavesBlock:53-56] LeavesBlock.getBlockSupportShape = empty (direct) */
  if (TY(st) == T_LEAVES) return 0;
  return collisionShape(s, p, st, o);
}
typedef struct { uint16_t m[16]; int out; } Face;   /* m[u] bit v: in-plane cell (u, v), u < v axis order; out: part outside 0..16 */
/* @ref C-only [H]: VoxelShape.getFaceShape: the boxes crossing the slice just inside the face, rasterised on the 16 x 16 face grid; parts outside the cell set `out` */
static void faceOf(const Box *b, int n, int d, Face *f) {
  int ax = AXIS[d], pos = OFF[d] > 0, u = ax == 0 ? 1 : 0, v = ax == 2 ? 1 : 2;
  memset(f, 0, sizeof *f);
  for (int i = 0; i < n; i++) {
    int in = pos ? (b[i].a[ax] < 16 && b[i].b[ax] >= 16) : (b[i].a[ax] <= 0 && b[i].b[ax] > 0);
    if (!in) continue;
    for (int x = b[i].a[u]; x < b[i].b[u]; x++) for (int y = b[i].a[v]; y < b[i].b[v]; y++) {
      if (x < 0 || x >= 16 || y < 0 || y >= 16) f->out = 1; else f->m[x] |= (uint16_t)(1u << y);
    }
  }
}
/* @ref Java: [WallBlock:155-157] (no Lean model: linked directly) */
static int faceCovers(const Face *f, int u0, int v0, int u1, int v1) {   /* the rectangle is inside the face */
  for (int x = u0; x < u1; x++) for (int y = v0; y < v1; y++) if (!(f->m[x] >> y & 1)) return 0;
  return 1;
}
/* @ref Java: [SupportType:12-17] (no Lean model: linked directly) */
static int faceFull(const Face *f) { return !f->out && faceCovers(f, 0, 0, 16, 16); }   /* Block.isFaceFull */
/* BlockState.isFaceSturdy(level, pos, d, FULL / RIGID) [SupportType]; RIGID = face covers block minus column(12) */
/* @ref Java: [SupportType:12-17] (no Lean model: linked directly) */
static int sturdyFull(St *s, Pos p, BS st, int d) { Box b[16]; Face f; faceOf(b, supportShape(s, p, st, b), d, &f); return faceFull(&f); }
/* @ref Java: [SupportType:26-33] (no Lean model: linked directly) */
static int sturdyRigid(St *s, Pos p, BS st, int d) {
  Box b[16]; Face f; faceOf(b, supportShape(s, p, st, b), d, &f);
  return faceCovers(&f, 0, 0, 16, 2) && faceCovers(&f, 0, 14, 16, 16) && faceCovers(&f, 0, 0, 2, 16) && faceCovers(&f, 14, 0, 16, 16);
}
/* @ref Java: [BaseRailBlock:55-57] (no Lean model: linked directly) */
static int canSupportRigid(St *s, Pos q) { return sturdyRigid(s, q, get(s, q), D_UP); }   /* BaseRailBlock.canSupportRigidBlock */

/* ------------------------------------------------------------------ Walls (WallBlock) */
/* @ref Java: [WallBlock:98-102] (no Lean model: linked directly) */
static inline int cwDir(int d) { return d == D_NORTH ? D_EAST : d == D_EAST ? D_SOUTH : d == D_SOUTH ? D_WEST : D_NORTH; }
/* WallBlock.connectsTo: wall tag, or a sturdy face (no block of the model is an exception), or a fence gate across */
/* @ref Java: [WallBlock:98-102] (no Lean model: linked directly) */
static int wallConnects(BS nb, int faceSolid, int dir) {
  /* @java [FenceGateBlock:199-201] FenceGateBlock.connectsToDirection (direct) */
  /* @java [Block:245-253] isExceptionForConnection (leaves) (direct) */
  return TY(nb) == T_WALL || (TY(nb) != T_LEAVES && faceSolid) || (TY(nb) == T_GATE && AXIS[FA(nb)] == AXIS[cwDir(dir)]);
}
/* @ref Java: [WallBlock:240-246] (no Lean model: linked directly) */
static int wallSideState(int conn, const Face *above, int d) {   /* makeWallState with TEST_SHAPES_WALL */
  if (!conn) return WS_NONE;
  /* @java [WallBlock:44-45] TEST_SHAPE_POST, TEST_SHAPES_WALL (direct) */
  int c = d == D_NORTH ? faceCovers(above, 7, 0, 9, 9) : d == D_SOUTH ? faceCovers(above, 7, 7, 9, 16)
        : d == D_EAST ? faceCovers(above, 7, 7, 16, 9) : faceCovers(above, 0, 7, 9, 9);
  return c ? WS_TALL : WS_LOW;
}
/* WallBlock.updateShape(level, state, topPos, topNeighbour, n, e, s, w) + shouldRaisePost */
/* @ref Java: [WallBlock:188-201] (no Lean model: linked directly) */
static BS wallShape(St *s, Pos topPos, BS top, int cn, int ce, int cs, int cw) {
  Box b[16]; Face f; faceOf(b, collisionShape(s, topPos, top, b), D_DOWN, &f);
  int n = wallSideState(cn, &f, D_NORTH), e = wallSideState(ce, &f, D_EAST), so = wallSideState(cs, &f, D_SOUTH), w = wallSideState(cw, &f, D_WEST);
  /* @java [WallBlock:203-224] WallBlock.shouldRaisePost (direct, 8 lines) */
  int up;
  if (TY(top) == T_WALL && B1(top)) up = 1;
  else {
    int sN = so == WS_NONE, wN = w == WS_NONE, eN = e == WS_NONE, nN = n == WS_NONE;
    if ((nN && sN && wN && eN) || nN != sN || wN != eN) up = 1;
    else if ((n == WS_TALL && so == WS_TALL) || (e == WS_TALL && w == WS_TALL)) up = 0;
    /* @java [WallBlock:44-45] TEST_SHAPE_POST, TEST_SHAPES_WALL (direct) */
    else up = faceCovers(&f, 7, 7, 9, 9);   /* WALL_POST_OVERRIDE: no such block in the model; TEST_SHAPE_POST */
  }
  return WALL(up, n, e, so, w);
}
/* LeavesBlock.getDistanceAt: PREVENTS_NEARBY_LEAF_DECAY (= #logs: none in the set) -> 0, leaves -> DISTANCE, else 7 */
/* @ref Java: [LeavesBlock:123-133] (no Lean model: linked directly) */
static inline int leavesDistAt(BS b) { return TY(b) == T_LEAVES ? leavesDist(b) : 7; }
/* LeavesBlock.updateDistance: Direction.values() order, stop at 1 */
/* @ref Java: [LeavesBlock:108-121] (no Lean model: linked directly) */
static BS leavesUpdateDistance(St *s, BS st, Pos p) {
  int nd = 7;
  for (int d = 0; d < 6; d++) { int v = leavesDistAt(get(s, rel(p, d, 1))) + 1; if (v < nd) nd = v; if (nd == 1) break; }
  return LEAVES(nd, B1(st));
}
/* @ref Lean: Engine.lean:127 updateShape | Java: per statement below */
static BS updateShape(St *s, BS st, Pos p, int d, BS ns) {
  switch (TY(st)) {
  /* @java [LeavesBlock:86-106] LeavesBlock.updateShape (direct, 4 lines) */
  case T_LEAVES: {
    int dn = leavesDistAt(ns) + 1;
    if (dn != 1 || leavesDist(st) != dn) scheduleTick(s, p, T_LEAVES, 1);
    return st; }
  /* @java [BaseCoralPlantTypeBlock:64-88] dead coral fan updateShape / canSurvive (direct, 3 lines) */
  case T_CORAL: {
    if (d == D_DOWN) { Pos b = rel(p, D_DOWN, 1); if (!sturdyFull(s, b, get(s, b), D_UP)) return AIR; }
    return st; }
  /* @java [FallingBlock:30-42] FallingBlock.updateShape (direct, 3 lines) */
  case T_FSAND: case T_ANVIL:                                  /* FallingBlock.updateShape */
    scheduleTick(s, p, TY(st), 2);
    return st;
  /* @java [FenceGateBlock:69-86] FenceGateBlock.updateShape (in_wall) (direct, 4 lines) */
  case T_GATE: {                                               /* FenceGateBlock.updateShape */
    if (AXIS[cwDir(FA(st))] != AXIS[d]) return st;
    int inWall = TY(ns) == T_WALL || TY(get(s, rel(p, opp(d), 1))) == T_WALL;
    return GATE(FA(st), B2(st), B1(st), inWall); }
  /* @java [WallBlock:128-149] WallBlock.updateShape (direct, 9 lines) */
  case T_WALL: {                                               /* WallBlock.updateShape: DOWN no change, UP topUpdate, sides sideUpdate */
    if (d == D_DOWN) return st;
    int c[6] = {0, 0, wallSide(st, D_NORTH) != WS_NONE, wallSide(st, D_SOUTH) != WS_NONE, wallSide(st, D_WEST) != WS_NONE, wallSide(st, D_EAST) != WS_NONE};
    /* @java [WallBlock:159-165] WallBlock.topUpdate (direct) */
    if (d == D_UP) return wallShape(s, rel(p, D_UP, 1), ns, c[D_NORTH], c[D_EAST], c[D_SOUTH], c[D_WEST]);
    /* @java [WallBlock:167-186] WallBlock.sideUpdate (direct, 3 lines) */
    Pos np = rel(p, d, 1);
    c[d] = wallConnects(ns, sturdyFull(s, np, ns, opp(d)), opp(d));
    return wallShape(s, rel(p, D_UP, 1), get(s, rel(p, D_UP, 1)), c[D_NORTH], c[D_EAST], c[D_SOUTH], c[D_WEST]); }
  /* @java [ObserverBlock:56-78] (Lean Engine.lean:126, 3 lines) */
  case T_OBS:
    if (!B1(st) && (int)FA(st) == d && !hasTick(s, p, T_OBS)) scheduleTick(s, p, T_OBS, 2);
    return st;
  /* @java [PistonHeadBlock:83-96] PistonHeadBlock.updateShape (Lean Engine.lean:125, 3 lines) */
  case T_HEAD:
    if (opp(d) == facing(st) && !headSurvives(s, st, p)) return AIR;
    return st;
  /* @java [NoteBlock:63-78] NoteBlock.updateShape (Lean Engine.lean:126, 3 lines) */
  case T_NOTE:
    if (AXIS[d] == 1) return NOTE(noteInstrument(s, p), NOTEV(st), B1(st));
    return st;
  default: return st;
  }
}
/* @ref Lean: Engine.lean:140 updateFromNeighbourShapes | Java: [Block:194-204] */
static BS updateFromNeighbourShapes(St *s, BS st, Pos p) {
  for (int i = 0; i < 6; i++) { int d = SHAPE_ORDER[i]; BS ns = get(s, rel(p, d, 1)); st = updateShape(s, st, p, d, ns); }
  return st;
}
/* @ref Lean: Engine.lean:146 playNote | Java: [NoteBlock:94-99] */
static void playNote(St *s, BS st, Pos p) {
  if (TY(st) == T_NOTE && isAirB(get(s, rel(p, D_UP, 1)))) blockEvent(s, p, T_NOTE, 0, 0);
}

/* ------------------------------------------------------------------ Engine (fuelled) */
static int setBlock(St *s, int n, Pos p, BS st, int flags, int limit);
static int chunkSet(St *s, int n, Pos p, BS st, int flags, BS *old);
static void onPlace(St *s, int n, BS st, Pos p, BS old, int moved);
static void affectRemoval(St *s, int n, BS st, Pos p, int moved);
static void neighborChanged(St *s, int n, BS st, Pos p, int src, int moved);
static BS railOnPlaceUpdate(St *s, int n, BS st, Pos p, int moved);
static void railNeighborChanged(St *s, int n, BS st, Pos p, int src, int moved);
static void detectorCheckPressed(St *s, int n, Pos p, BS st);
static int detectorMinecartIn(St *s, Pos p);                    /* ument.h: getInteractingMinecartOfType(..).isEmpty() == false */
static void updateOrDestroy(St *s, int n, BS old, BS nw, Pos p, int flags, int limit);
static int destroyBlock(St *s, int n, Pos p, int drop, int limit);
static void tntPrime(St *s, int n, Pos p);                       /* ument.h: TntBlock.prime -> new PrimedTnt + addFreshEntity */
static void updateNeighborsAt(St *s, int n, Pos p, int blk);
static void updateNeighbourShapes(St *s, int n, BS st, Pos p, int flags, int limit);
static void addAndRun(St *s, int n, Upd u);
static void runUpdates(St *s, int n);
static void innerRun(St *s, int n);
static int runNext(St *s, int n, Upd *u);
static void updateNeighborsInFront(St *s, int n, Pos p, BS st);
static void checkIfExtend(St *s, int n, Pos p, BS st);
static int triggerEvent(St *s, int n, BS st, Pos p, int b0, int b1);
static int moveBlocks(St *s, int n, Pos pistonPos, int dir, int sticky, int extending);
static void beFinalTick(St *s, int n, int id);
static void beTick(St *s, int n, int id);
static void blockTick(St *s, int n, Pos p, int t);
static void fbFall(St *s, int n, Pos p, BS st);                 /* ument.h: FallingBlockEntity.fall */
static void pistonEntities(St *s, int n, int id, float newProgress);   /* ument.h: moveCollidedEntities + moveStuckEntities */
static void entityPhase(St *s, int n);                          /* ument.h: entityTickList.forEach */

/* @ref Lean: Engine.lean:24 bit | Java: no ref in Lean */
static inline int bit(int flags, int k) { return (flags & k) != 0; }
/* @ref Lean: Engine.lean:27 clr | Java: no ref in Lean */
static inline int clr(int flags, int k) { return flags & ~k; }
/* @ref C-only [H]: packs a SimpleNeighborUpdate (pos, source block) into an 8-byte queue entry */
static inline Upd uSimple(Pos p, int src) { Upd u = {p, U_SIMPLE | (uint32_t)src << 2, AIR, 0}; return u; }
/* @ref C-only [H]: packs a MultiNeighborUpdate (pos, source block, skipped direction, next index in UPDATE_ORDER) into an 8-byte queue entry */
static inline Upd uMulti(Pos p, int blk, int skip) {   /* skip = -1: none */
  uint32_t sk = skip < 0 ? 7u : (uint32_t)skip, next = UPDATE_ORDER[0] == sk ? 1u : 0u;
  Upd u = {p, U_MULTI | (uint32_t)blk << 2 | sk << 7 | next << 10, AIR, 0}; return u;
}
/* @ref C-only [H]: packs a ShapeUpdate (pos, direction, flags, limit) into an 8-byte queue entry; flags or limit >= 1024 stops the run with 254 */
static inline Upd uShape(St *s, int dir, Pos p, BS ns, int flags, int limit) {
  if ((unsigned)flags >= 1024u || (unsigned)limit >= 1024u) OVF(s);
  Upd u = {p, U_SHAPE | (uint32_t)dir << 2 | (uint32_t)flags << 13, ns, (uint32_t)limit}; return u;
}
/* @ref Java: [ServerLevel:1198-1202] (no Lean model: linked directly) */
static inline Upd uFull(Pos p, BS st, int src, int moved) { Upd u = {p, U_FULL | (uint32_t)src << 2 | (uint32_t)(moved != 0) << 7, st, 0}; return u; }

/* @ref Lean: Engine.lean:158 setBlock | Java: [Level:216-262] */
static int setBlock(St *s, int n, Pos p, BS st, int flags, int limit) {
  if (n == 0) OOS(s);
  n--;
  BS old;
  if (!chunkSet(s, n, p, st, flags, &old)) return 0;
  if (get(s, p) == st) {
    if (bit(flags, 1)) updateNeighborsAt(s, n, p, btype(old));
    if (!bit(flags, 16) && limit > 0) updateNeighbourShapes(s, n, st, p, clr(flags, 33), limit - 1);
  }
  return 1;
}
/* @ref Lean: Engine.lean:171 chunkSet | Java: [LevelChunk:271-354] */
static int chunkSet(St *s, int n, Pos p, BS st, int flags, BS *oldOut) {
  if (n == 0) OOS(s);
  n--;
  BS old = get(s, p);
  if (old == st) return 0;
  writeCell(s, p, st);
  int changed = btype(old) != btype(st);
  int moved = bit(flags, 64);
  if (changed && hasBE(old)) {
    /* @java [PistonMovingBlockEntity:283-285] preRemoveSideEffects (Lean Engine.lean:182) */
    if (!bit(flags, 256)) { int id = getBE(s, p); if (id >= 0) beFinalTick(s, n, id); }
    removeBlockEntity(s, p);
  }
  if (changed && (bit(flags, 1) || moved)) affectRemoval(s, n, old, p, moved);
  if (btype(get(s, p)) != btype(st)) return 0;
  if (!bit(flags, 512)) onPlace(s, n, st, p, old, moved);
  if (hasBE(st) && btype(get(s, p)) == btype(st)) {
    int id = getBE(s, p);
    if (id >= 0) { s->bes[id].cached = st; updateTicker(s, id); }
  }
  *oldOut = old;
  return 1;
}
/* @ref Lean: Engine.lean:195 onPlace | Java: per statement below */
static void onPlace(St *s, int n, BS st, Pos p, BS old, int moved) {
  if (n == 0) OOS(s);
  n--;
  /* @java [FallingBlock:25-27] FallingBlock.onPlace (direct, 2 lines) */
  if (TY(st) == T_FSAND || TY(st) == T_ANVIL) {           /* FallingBlock.onPlace */
    scheduleTick(s, p, TY(st), 2);
  /* @java [BaseRailBlock:60-64] BaseRailBlock.onPlace (direct, 9 lines) */
  } else if (isRailT(TY(st))) {                            /* BaseRailBlock.onPlace / DetectorRailBlock.onPlace */
    if (btype(old) != btype(st)) {
      BS u = railOnPlaceUpdate(s, n, st, p, moved);
      /* @java [DetectorRailBlock:120-125] DetectorRailBlock.onPlace (direct) */
      if (TY(st) == T_DRAIL) detectorCheckPressed(s, n, p, u);
    }
  /* @java [TntBlock:44-50] TntBlock.onPlace (direct, 2 lines) */
  } else if (TY(st) == T_TNT) {
    if (btype(old) != T_TNT && hasNeighborSignal(s, p)) { tntPrime(s, n, p); setBlock(s, n, p, AIR, 3, 512); }
  /* @java [PistonBaseBlock:79-86] BlockState.onPlace dispatch. Piston (Lean Engine.lean:194, 2 lines) */
  } else if (TY(st) == T_PISTON) {
    if (btype(old) != btype(st) && getBE(s, p) < 0) checkIfExtend(s, n, p, st);
  /* @java [ObserverBlock:113-122] observer (Lean Engine.lean:194, 5 lines) */
  } else if (TY(st) == T_OBS && B1(st)) {
    if (btype(old) != T_OBS && !hasTick(s, p, T_OBS)) {
      BS ns = OBS(FA(st), 0);
      setBlock(s, n, p, ns, 18, 512);
      updateNeighborsInFront(s, n, p, ns);
    }
  }
}
/* @ref Lean: Engine.lean:210 affectRemoval | Java: per statement below */
static void affectRemoval(St *s, int n, BS st, Pos p, int moved) {
  if (n == 0) OOS(s);
  n--;
  /* @java [BaseRailBlock:117-128] BaseRailBlock.affectNeighborsAfterRemoval (direct, 5 lines) */
  if (isRailT(TY(st))) {                                    /* BaseRailBlock.affectNeighborsAfterRemoval */
    if (!moved) {
      if (isSlope(railShape(st))) updateNeighborsAt(s, n, rel(p, D_UP, 1), TY(st));
      if (TY(st) != T_RAIL) { updateNeighborsAt(s, n, p, TY(st)); updateNeighborsAt(s, n, rel(p, D_DOWN, 1), TY(st)); }
    }
  /* @java [ObserverBlock:124-129] affectNeighborsAfterRemoval dispatch. Observer (Lean Engine.lean:209, 2 lines) */
  } else if (TY(st) == T_OBS && B1(st)) {
    if (hasTick(s, p, T_OBS)) updateNeighborsInFront(s, n, p, OBS(FA(st), 0));
  /* @java [PistonHeadBlock:74-80] head (Lean Engine.lean:209, 3 lines) */
  } else if (TY(st) == T_HEAD) {
    Pos bp = rel(p, opp(facing(st)), 1);
    if (fittingBase(st, get(s, bp))) destroyBlock(s, n, bp, 1, 512);   /* level.destroyBlock(basePos, true) */
  }
}
/* @ref Lean: Engine.lean:224 neighborChanged | Java: [NeighborUpdater:61-93] */
static void neighborChanged(St *s, int n, BS st, Pos p, int src, int moved) {
  if (n == 0) OOS(s);
  n--;
  switch (TY(st)) {
  /* @java [PistonBaseBlock:70-77] Piston (Lean Engine.lean:222) */
  case T_PISTON: checkIfExtend(s, n, p, st); break;
  /* @java [PistonHeadBlock:104-113] head (Lean Engine.lean:222) */
  case T_HEAD: if (headSurvives(s, st, p)) addAndRun(s, n, uSimple(rel(p, opp(facing(st)), 1), src)); break;
  /* @java [RedstoneLampBlock:28-42] lamp (Lean Engine.lean:222, 4 lines) */
  case T_LAMP: {
    int lit = B1(st), sig = hasNeighborSignal(s, p);
    if (lit != sig) { if (lit) scheduleTick(s, p, T_LAMP, 4); else setBlock(s, n, p, LAMP(1), 2, 512); }
    break; }
  /* @java [NoteBlock:80-92] note block (Lean Engine.lean:223, 4 lines) */
  case T_NOTE: {
    int sig = hasNeighborSignal(s, p);
    if (sig != (int)B1(st)) { if (sig) playNote(s, st, p); setBlock(s, n, p, NOTE(INS(st), NOTEV(st), sig), 3, 512); }
    break; }
  /* @java [TrapDoorBlock:116-132] iron trapdoor neighborChanged (sound and waterlogging omitted) (Lean Engine.lean:241, 4 lines) */
  case T_TRAP: {
    int sig = hasNeighborSignal(s, p);
    if (sig != (int)B1(st)) setBlock(s, n, p, TRAP(FA(st), B2(st), sig, sig), 2, 512);
    break; }
  /* @java [FenceGateBlock:172-192] FenceGateBlock.neighborChanged (direct, 8 lines) */
  case T_GATE: {                                            /* FenceGateBlock.neighborChanged (sound, game event: E4) */
    int sig = hasNeighborSignal(s, p);
    if ((int)B1(st) != sig) setBlock(s, n, p, GATE(FA(st), sig, sig, B3(st)), 2, 512);
    break; }
  /* @java [TntBlock:52-59] TntBlock.neighborChanged (direct, 3 lines) */
  case T_TNT:
    if (hasNeighborSignal(s, p)) { tntPrime(s, n, p); setBlock(s, n, p, AIR, 3, 512); }
    break;
  /* @java [BaseRailBlock:76-88] BaseRailBlock.neighborChanged (drop + removeBlock) (direct) */
  case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL: railNeighborChanged(s, n, st, p, src, moved); break;
  /* @java [BlockBehaviour:155-158] all others: default no-op (Lean Engine.lean:223) */
  default: break;
  }
}
/* @ref Lean: Engine.lean:247 updateOrDestroy | Java: [Block:212-229] */
static void updateOrDestroy(St *s, int n, BS old, BS nw, Pos p, int flags, int limit) {
  if (n == 0) OOS(s);
  n--;
  if (nw != old) {
    if (isAirB(nw)) destroyBlock(s, n, p, (flags & 32) == 0, limit);
    else setBlock(s, n, p, nw, clr(flags, 32), limit);
  }
}
/* @ref Lean: Engine.lean:255 destroyBlock | Java: [Level:274-293] */
static int destroyBlock(St *s, int n, Pos p, int drop, int limit) {
  if (n == 0) OOS(s);
  n--;
  if (isAirB(get(s, p))) return 0;
  (void)drop;   /* Core_tnt: drops ignored (E2); no random generator emulation (popResource draws not modelled) */
  return setBlock(s, n, p, AIR, 3, limit);
}
/* @ref Lean: Engine.lean:262 updateNeighborsAt | Java: [ServerLevel:1176-1183] */
static void updateNeighborsAt(St *s, int n, Pos p, int blk) {
  if (n == 0) OOS(s);
  addAndRun(s, n - 1, uMulti(p, blk, -1));
}
/* @ref Lean: Engine.lean:267 updateNeighbourShapes | Java: [BlockBehaviour:735-742] */
static void updateNeighbourShapes(St *s, int n, BS st, Pos p, int flags, int limit) {
  if (n == 0) OOS(s);
  n--;
  /* @java [Level:320-329] Level.neighborShapeChanged (Lean Engine.lean:266) */
  for (int i = 0; i < 6; i++) { int d = SHAPE_ORDER[i]; addAndRun(s, n, uShape(s, opp(d), rel(p, d, 1), st, flags, limit)); }
}
/* @ref Lean: Engine.lean:273 addAndRun | Java: [CollectingNeighborUpdater:68-85] */
static void addAndRun(St *s, int n, Upd u) {
  if (n == 0) OOS(s);
  n--;
  int running = s->upCount > 0;
  s->upCount++;
  if (running) { if (s->nadded >= MAXUP) OVF(s); s->added[s->nadded++] = u; }
  else { if (s->nstack >= MAXUP) OVF(s); s->stack[s->nstack++] = u; }
  if (!running) runUpdates(s, n);
}
/* @ref Lean: Engine.lean:285 runUpdates | Java: [CollectingNeighborUpdater:87-112] */
static void runUpdates(St *s, int n) {
  for (;;) {
    if (n == 0) OOS(s);
    n--;
    if (s->nstack == 0 && s->nadded == 0) { s->upCount = 0; return; }
    if (s->nstack + s->nadded > MAXUP) OVF(s);
    for (int i = s->nadded - 1; i >= 0; i--) s->stack[s->nstack++] = s->added[i];   /* added[0] ends on top */
    s->nadded = 0;
    innerRun(s, n);
  }
}
/* @ref Lean: Engine.lean:299 innerRun | Java: [CollectingNeighborUpdater:95-105] */
static void innerRun(St *s, int n) {
  for (;;) {
    if (n == 0) OOS(s);
    n--;
    if (s->nstack == 0) return;
    /* in place: while runNext runs, upCount > 0, so new updates go to `added`, never to `stack` */
    if (!runNext(s, n, &s->stack[s->nstack - 1])) { s->nstack--; return; }
    if (s->nadded != 0) return;
  }
}
/* @ref Lean: Engine.lean:313 runNext | Java: per statement below */
static int runNext(St *s, int n, Upd *u) {
  if (n == 0) OOS(s);
  n--;
  switch (UK(*u)) {
  /* @java [CollectingNeighborUpdater:205-208] SimpleNeighborUpdate.runNext (Lean Engine.lean:311) */
  case U_SIMPLE: neighborChanged(s, n, get(s, u->p), u->p, UA(*u), 0); return 0;
  /* @java [CollectingNeighborUpdater:114-121] FullNeighborUpdate.runNext (direct) */
  case U_FULL: neighborChanged(s, n, u->st, u->p, UA(*u), USKIP(*u)); return 0;
  /* @java [CollectingNeighborUpdater:147-169] MultiNeighborUpdate.runNext (Lean Engine.lean:311, 9 lines) */
  case U_MULTI: {
    uint32_t next = UNEXT(*u), sk = USKIP(*u);
    if (next >= 6) return 0;
    Pos np = rel(u->p, UPDATE_ORDER[next], 1);
    next++;
    if (next < 6 && UPDATE_ORDER[next] == sk) next++;
    u->w = (u->w & ~(7u << 10)) | next << 10;
    neighborChanged(s, n, get(s, np), np, UA(*u), 0);
    return next < 6; }
  /* @java [CollectingNeighborUpdater:192-194] ShapeUpdate.runNext (Lean Engine.lean:311, 6 lines) */
  default: {
    /* @java [NeighborUpdater:36-59] NeighborUpdater.executeShapeUpdate (Lean Engine.lean:326, 3 lines) */
    BS cur = get(s, u->p);
    BS nw = updateShape(s, cur, u->p, UA(*u), u->st);
    updateOrDestroy(s, n, cur, nw, u->p, UFLAGS(*u), ULIMIT(*u));
    return 0; }
  }
}
/* @ref Lean: Engine.lean:333 updateNeighborsInFront | Java: [ObserverBlock:80-86] */
static void updateNeighborsInFront(St *s, int n, Pos p, BS st) {
  if (n == 0) OOS(s);
  n--;
  int d = facing(st);
  Pos op = rel(p, opp(d), 1);
  addAndRun(s, n, uSimple(op, T_OBS));
  addAndRun(s, n, uMulti(op, T_OBS, d));
}
/* @ref Lean: Engine.lean:342 checkIfExtend | Java: [PistonBaseBlock:93-114] */
static void checkIfExtend(St *s, int n, Pos p, BS st) {
  if (n == 0) OOS(s);
  if (TY(st) != T_PISTON) return;
  int dir = FA(st), extended = B1(st);
  int ext = pistonSignal(s, p, dir);
  if (ext && !extended) {
    RSt r;
    int v = resolve(s, p, dir, 1, &r);
    if (v == R_NONE) OOS(s);
    if (v == R_TRUE) blockEvent(s, p, btype(st), 0, dir);
  } else if (!ext && extended) {
    Pos pp = rel(p, dir, 2);
    int ev = 1;
    BS m = get(s, pp);
    if (TY(m) == T_MOVING && (int)FA(m) == dir) {
      int id = getBE(s, pp);
      if (id >= 0) {
        BE *be = &s->bes[id];
        if (be->extending && (be->progressO < 1 || s->gameTime == be->lastTicked || s->handling)) ev = 2;
      }
    }
    blockEvent(s, p, btype(st), ev, dir);
  }
}
/* @ref Lean: Engine.lean:374 triggerEvent | Java: per statement below */
static int triggerEvent(St *s, int n, BS st, Pos p, int b0, int b1) {
  if (n == 0) OOS(s);
  n--;
  /* @java [PistonBaseBlock:139-211] BlockState.triggerEvent dispatch: piston (Lean Engine.lean:371, 41 lines) */
  if (TY(st) == T_PISTON) {
    int sticky = B2(st), dir = FA(st);
    BS extendedState = PISTON(sticky, dir, 1);
    int sig = pistonSignal(s, p, dir);
    if (sig && (b0 == 1 || b0 == 2)) { setBlock(s, n, p, extendedState, 2, 512); return 0; }
    if (!sig && b0 == 0) return 0;
    if (b0 == 0) {
      if (!moveBlocks(s, n, p, dir, sticky, 1)) return 0;
      setBlock(s, n, p, extendedState, 67, 512);
      return 1;
    } else if (b0 == 1 || b0 == 2) {
      int id0 = getBE(s, rel(p, dir, 1));
      if (id0 >= 0) beFinalTick(s, n, id0);
      BS mp = MOVING(sticky, dir);
      setBlock(s, n, p, mp, 276, 512);
      /* @java [Direction:62] (Lean Basic.lean:31) */
      int id = newBE(s, p, mp, PISTON(sticky, (b1 & 7) % 6, 0), dir, 0, 1);
      setBlockEntity(s, id);
      updateNeighborsAt(s, n, p, T_MOVING);
      updateNeighbourShapes(s, n, mp, p, 2, 512);
      if (sticky) {
        Pos two = rel(p, dir, 2);
        BS ms = get(s, two);
        int piece = 0;
        if (TY(ms) == T_MOVING) {
          int j = getBE(s, two);
          if (j >= 0) { BE *e = &s->bes[j]; if (e->dir == dir && e->extending) { beFinalTick(s, n, j); piece = 1; } }
        }
        if (!piece) {
          if (b0 != 1 || isAirB(ms) || !isPushable(ms, opp(dir), 0, dir) ||
              (pushReaction(ms) != PR_PUSHPULL && btype(ms) != T_PISTON && btype(ms) != T_STICKY))
            /* @java [Level:268-271] removeBlock (Lean Engine.lean:417) */
            setBlock(s, n, rel(p, dir, 1), AIR, 3, 512);
          else moveBlocks(s, n, p, dir, sticky, 0);
        }
      /* @java [Level:268-271] removeBlock (Lean Engine.lean:417) */
      } else setBlock(s, n, rel(p, dir, 1), AIR, 3, 512);
      return 1;
    }
    return 1;
  }
  /* @java [NoteBlock:140-168] (Lean Engine.lean:372) */
  if (TY(st) == T_NOTE) return 1;
  /* @java [BaseEntityBlock:19-23] moving piston = BaseEntityBlock (Lean Engine.lean:372) */
  if (TY(st) == T_MOVING) { (void)getBE(s, p); return 0; }
  /* @java [BlockBehaviour:214] others false (Lean Engine.lean:373) */
  return 0;
}
/* @ref Lean: Engine.lean:428 moveBlocks | Java: [PistonBaseBlock:257-357] */
static int moveBlocks(St *s, int n, Pos pistonPos, int dir, int sticky, int extending) {
  if (n == 0) OOS(s);
  n--;
  Pos armPos = rel(pistonPos, dir, 1);
  if (!extending && TY(get(s, armPos)) == T_HEAD) setBlock(s, n, armPos, AIR, 276, 512);
  RSt r;
  int v = resolve(s, pistonPos, dir, extending, &r);
  if (v == R_NONE) OOS(s);
  if (v == R_FALSE) return 0;
  BS shapes[MAXL];
  for (int i = 0; i < r.np; i++) shapes[i] = get(s, r.push[i]);
  int pushDir = extending ? dir : opp(dir);
  BS toUpdate[2 * MAXL]; int nu = 0;
  Pos removed[MAXL + 1]; int nr = 0;
  /* @java [PistonBaseBlock:283-295] toDestroy loop: dropResources (ignored) + setBlock(AIR, 18) (direct, 4 lines) */
  for (int i = r.nd - 1; i >= 0; i--) {
    BS st = get(s, r.destroy[i]);
    setBlock(s, n, r.destroy[i], AIR, 18, 512);
    toUpdate[nu++] = st;
  }
  for (int i = r.np - 1; i >= 0; i--) {
    Pos pos = r.push[i];
    BS bs = get(s, pos);
    Pos dest = rel(pos, pushDir, 1);
    removed[nr++] = dest;
    BS actual = MOVING(0, dir);
    setBlock(s, n, dest, actual, 324, 512);
    int id = newBE(s, dest, actual, shapes[i], dir, extending, 0);
    setBlockEntity(s, id);
    toUpdate[nu++] = bs;
  }
  if (extending) {
    BS headSt = HEAD(sticky, dir, 0), mp = MOVING(sticky, dir);
    removed[nr++] = armPos;
    setBlock(s, n, armPos, mp, 324, 512);
    int id = newBE(s, armPos, mp, headSt, dir, 1, 1);
    setBlockEntity(s, id);
  }
  int order[MAXL];
  /* @java [PistonBaseBlock:268-276,300-316,320-332] (Lean HashOrder.lean:3, 4 lines) */
  int m = hmIterOrder(s, r.push, r.np, removed, nr, order);
  if (m < 0) OOS(s);
  for (int i = 0; i < m; i++) setBlock(s, n, r.push[order[i]], AIR, 82, 512);
  for (int i = 0; i < m; i++) updateNeighbourShapes(s, n, AIR, r.push[order[i]], 2, 512);
  int idx = 0;
  for (int i = r.nd - 1; i >= 0; i--) {
    BS st = idx < nu ? toUpdate[idx] : AIR; idx++;
    affectRemoval(s, n, st, r.destroy[i], 0);
    updateNeighborsAt(s, n, r.destroy[i], btype(st));
  }
  for (int i = r.np - 1; i >= 0; i--) {
    updateNeighborsAt(s, n, r.push[i], btype(idx < nu ? toUpdate[idx] : AIR));
    idx++;
  }
  if (extending) updateNeighborsAt(s, n, armPos, T_HEAD);
  return 1;
}
/* @ref Lean: Engine.lean:488 beFinalTick | Java: [PistonMovingBlockEntity:259-280] */
static void beFinalTick(St *s, int n, int id) {
  if (n == 0) OOS(s);
  n--;
  BE be = s->bes[id];
  if (be.hasLevel && be.progressO < 2) {
    s->bes[id].progress = 2; s->bes[id].progressO = 2;
    removeBlockEntity(s, be.pos);
    s->bes[id].removed = 1;
    if (TY(get(s, be.pos)) == T_MOVING) {
      BS ns = be.source ? AIR : updateFromNeighbourShapes(s, be.moved, be.pos);
      setBlock(s, n, be.pos, ns, 3, 512);
      addAndRun(s, n, uSimple(be.pos, btype(ns)));
    }
  }
}
/* @ref Lean: Engine.lean:505 beTick | Java: [PistonMovingBlockEntity:291-324] */
static void beTick(St *s, int n, int id) {
  if (n == 0) OOS(s);
  n--;
  s->bes[id].lastTicked = s->gameTime;
  s->bes[id].progressO = s->bes[id].progress;
  BE be = s->bes[id];
  if (be.progressO >= 2) {
    removeBlockEntity(s, be.pos);
    s->bes[id].removed = 1;
    if (TY(get(s, be.pos)) == T_MOVING) {
      BS ns = updateFromNeighbourShapes(s, be.moved, be.pos);
      if (isAirB(ns)) {
        setBlock(s, n, be.pos, be.moved, 340, 512);
        updateOrDestroy(s, n, be.moved, ns, be.pos, 3, 512);
      } else {
        setBlock(s, n, be.pos, ns, 67, 512);
        addAndRun(s, n, uSimple(be.pos, btype(ns)));
      }
    }
  } else {
    /* @java [PistonMovingBlockEntity:318-320] newProgress = progress + 0.5F; moveCollidedEntities; moveStuckEntities (ument.h) (direct) */
    if (s->nlive) pistonEntities(s, n, id, (float)s->bes[id].progress * 0.5f + 0.5f);
    int v = s->bes[id].progress + 1; s->bes[id].progress = v > 2 ? 2 : v;
  }
}
/* @ref Lean: Engine.lean:529 blockTick | Java: [ServerLevel:829-834] */
static void blockTick(St *s, int n, Pos p, int t) {
  if (n == 0) OOS(s);
  n--;
  BS st = get(s, p);
  if (btype(st) != t) return;
  /* @java [ObserverBlock:44-54] BlockState.tick: observer (Lean Engine.lean:527, 4 lines) */
  if (TY(st) == T_OBS) {
    if (B1(st)) setBlock(s, n, p, OBS(FA(st), 0), 2, 512);
    else { setBlock(s, n, p, OBS(FA(st), 1), 2, 512); scheduleTick(s, p, T_OBS, 2); }
    updateNeighborsInFront(s, n, p, st);
  /* @java [RedstoneLampBlock:44-49] lamp (Lean Engine.lean:528, 2 lines) */
  } else if (st == LAMP(1)) {
    if (!hasNeighborSignal(s, p)) setBlock(s, n, p, LAMP(0), 2, 512);
  /* @java [FallingBlock:45-50] FallingBlock.tick: falls -> FallingBlockEntity.fall (direct, 3 lines) */
  } else if (TY(st) == T_FSAND || TY(st) == T_ANVIL) {      /* FallingBlock.tick: isFree(below) && y >= minY (no world limits: always) */
    /* @java [FallingBlock:59-61] FallingBlock.isFree: only air in the model (direct) */
    if (isAirB(get(s, rel(p, D_DOWN, 1)))) fbFall(s, n, p, st);   /* + AnvilBlock.falling: setHurtsEntities [AnvilBlock:78-80] */
  /* @java [DetectorRailBlock:60-64] DetectorRailBlock.tick (direct, 2 lines) */
  } else if (TY(st) == T_DRAIL) {                            /* DetectorRailBlock.tick */
    if (B1(st)) detectorCheckPressed(s, n, p, st);
  /* @java [LeavesBlock:75-78] LeavesBlock.tick: setBlockAndUpdate(updateDistance) (direct, 2 lines) */
  } else if (TY(st) == T_LEAVES) {
    setBlock(s, n, p, leavesUpdateDistance(s, st, p), 3, 512);
  }
}

/* ------------------------------------------------------------------ Rails (BaseRailBlock, RailState, PoweredRailBlock,
   DetectorRailBlock). Detector rails are pressed by minecarts (ument.h detectorMinecartIn). Items of popped rails: E2. */
typedef struct { Pos pos; BS st; int t, straight, nc; Pos c[4]; } RailSt;   /* RailState */
/* @ref Java: [RailState:34-77] (no Lean model: linked directly) */
static void rsConns(RailSt *r, int sh) {                    /* updateConnections */
  Pos p = r->pos; r->nc = 0;
#define RC(q) (r->c[r->nc++] = (q))
  switch (sh) {
  case RS_NS: RC(rel(p, D_NORTH, 1)); RC(rel(p, D_SOUTH, 1)); break;
  case RS_EW: RC(rel(p, D_WEST, 1)); RC(rel(p, D_EAST, 1)); break;
  case RS_AE: RC(rel(p, D_WEST, 1)); RC(rel(rel(p, D_EAST, 1), D_UP, 1)); break;
  case RS_AW: RC(rel(rel(p, D_WEST, 1), D_UP, 1)); RC(rel(p, D_EAST, 1)); break;
  case RS_AN: RC(rel(rel(p, D_NORTH, 1), D_UP, 1)); RC(rel(p, D_SOUTH, 1)); break;
  case RS_AS: RC(rel(p, D_NORTH, 1)); RC(rel(rel(p, D_SOUTH, 1), D_UP, 1)); break;
  case RS_SE: RC(rel(p, D_EAST, 1)); RC(rel(p, D_SOUTH, 1)); break;
  case RS_SW: RC(rel(p, D_WEST, 1)); RC(rel(p, D_SOUTH, 1)); break;
  case RS_NW: RC(rel(p, D_WEST, 1)); RC(rel(p, D_NORTH, 1)); break;
  case RS_NE: RC(rel(p, D_EAST, 1)); RC(rel(p, D_NORTH, 1)); break;
  }
#undef RC
}
/* @ref Java: [RailState:20-32] (no Lean model: linked directly) */
static void rsInit(RailSt *r, Pos p, BS st) { r->pos = p; r->st = st; r->t = TY(st); r->straight = TY(st) != T_RAIL; rsConns(r, railShape(st)); }
/* @ref Java: [RailState:94-110] (no Lean model: linked directly) */
static int rsGet(St *s, Pos p, RailSt *o) {                 /* getRail: at p, above, below */
  Pos q[3] = {p, rel(p, D_UP, 1), rel(p, D_DOWN, 1)};
  for (int i = 0; i < 3; i++) { BS b = get(s, q[i]); if (isRailT(TY(b))) { rsInit(o, q[i], b); return 1; } }
  return 0;
}
/* @ref Java: [RailState:116-125] (no Lean model: linked directly) */
static int rsHasConn(St *s, const RailSt *r, Pos q) {      /* hasConnection: same x and z */
  P3 a = toP3(s, q);
  for (int i = 0; i < r->nc; i++) { P3 c = toP3(s, r->c[i]); if (c.x == a.x && c.z == a.z) return 1; }
  return 0;
}
/* @ref Java: [RailState:79-88] (no Lean model: linked directly) */
static void rsRemoveSoft(St *s, RailSt *r) {                /* removeSoftConnections */
  for (int i = 0; i < r->nc; i++) {
    RailSt o;
    if (rsGet(s, r->c[i], &o) && rsHasConn(s, &o, r->pos)) r->c[i] = o.pos;
    else { for (int j = i; j + 1 < r->nc; j++) r->c[j] = r->c[j + 1]; r->nc--; i--; }
  }
}
/* @ref Java: [RailState:90-92] (no Lean model: linked directly) */
static int rsHasRail(St *s, Pos p) { return isRailT(TY(get(s, p))) || isRailT(TY(get(s, rel(p, D_UP, 1)))) || isRailT(TY(get(s, rel(p, D_DOWN, 1)))); }
/* @ref Java: [RailState:127-137] (no Lean model: linked directly) */
static int rsCountPotential(St *s, const RailSt *r) {
  static const uint8_t H[4] = {D_NORTH, D_EAST, D_SOUTH, D_WEST}; int k = 0;   /* Direction.Plane.HORIZONTAL */
  for (int i = 0; i < 4; i++) if (rsHasRail(s, rel(r->pos, H[i], 1))) k++;
  return k;
}
/* @ref Java: [RailState:139-141] (no Lean model: linked directly) */
static int rsCanConnectTo(St *s, const RailSt *r, const RailSt *o) { return rsHasConn(s, r, o->pos) || r->nc != 2; }
/* @ref Java: [RailState:143-206] (no Lean model: linked directly) */
static int railAbove(St *s, Pos p, int d) { return isRailT(TY(get(s, rel(rel(p, d, 1), D_UP, 1)))); }
/* @ref Java: [RailState:143-206] (no Lean model: linked directly) */
static void rsConnectTo(St *s, int n, RailSt *r, const RailSt *o) {   /* connectTo: writes r with its (possibly stale) state */
  if (r->nc >= 4) OVF(s);
  r->c[r->nc++] = o->pos;
  Pos p = r->pos;
  int N = rsHasConn(s, r, rel(p, D_NORTH, 1)), S = rsHasConn(s, r, rel(p, D_SOUTH, 1)), W = rsHasConn(s, r, rel(p, D_WEST, 1)), E = rsHasConn(s, r, rel(p, D_EAST, 1));
  int sh = -1;
  if (N || S) sh = RS_NS;
  if (W || E) sh = RS_EW;
  if (!r->straight) {
    if (S && E && !N && !W) sh = RS_SE;
    if (S && W && !N && !E) sh = RS_SW;
    if (N && W && !S && !E) sh = RS_NW;
    if (N && E && !S && !W) sh = RS_NE;
  }
  if (sh == RS_NS) { if (railAbove(s, p, D_NORTH)) sh = RS_AN; if (railAbove(s, p, D_SOUTH)) sh = RS_AS; }
  if (sh == RS_EW) { if (railAbove(s, p, D_EAST)) sh = RS_AE; if (railAbove(s, p, D_WEST)) sh = RS_AW; }
  if (sh < 0) sh = RS_NS;
  r->st = withRailShape(r->st, sh);
  setBlock(s, n, p, r->st, 3, 512);
}
/* @ref Java: [RailState:208-216] (no Lean model: linked directly) */
static int rsHasNeighborRail(St *s, const RailSt *r, Pos q) {
  RailSt nb;
  if (!rsGet(s, q, &nb)) return 0;
  rsRemoveSoft(s, &nb);
  return rsCanConnectTo(s, &nb, r);
}
/* @ref Java: [RailState:218-347] (no Lean model: linked directly) */
static BS rsPlace(St *s, int n, RailSt *r, int hasSignal, int first, int def) {   /* RailState.place */
  Pos p = r->pos;
  int N = rsHasNeighborRail(s, r, rel(p, D_NORTH, 1)), S = rsHasNeighborRail(s, r, rel(p, D_SOUTH, 1));
  int W = rsHasNeighborRail(s, r, rel(p, D_WEST, 1)), E = rsHasNeighborRail(s, r, rel(p, D_EAST, 1));
  int sh = -1, ns = N || S, we = W || E;
  if (ns && !we) sh = RS_NS;
  if (we && !ns) sh = RS_EW;
  int se = S && E, sw = S && W, ne = N && E, nw = N && W;
  if (!r->straight) {
    if (se && !N && !W) sh = RS_SE;
    if (sw && !N && !E) sh = RS_SW;
    if (nw && !S && !E) sh = RS_NW;
    if (ne && !S && !W) sh = RS_NE;
  }
  if (sh < 0) {
    if (ns && we) sh = def; else if (ns) sh = RS_NS; else if (we) sh = RS_EW;
    if (!r->straight) {
      if (hasSignal) { if (se) sh = RS_SE; if (sw) sh = RS_SW; if (ne) sh = RS_NE; if (nw) sh = RS_NW; }
      else { if (nw) sh = RS_NW; if (ne) sh = RS_NE; if (sw) sh = RS_SW; if (se) sh = RS_SE; }
    }
  }
  if (sh == RS_NS) { if (railAbove(s, p, D_NORTH)) sh = RS_AN; if (railAbove(s, p, D_SOUTH)) sh = RS_AS; }
  if (sh == RS_EW) { if (railAbove(s, p, D_EAST)) sh = RS_AE; if (railAbove(s, p, D_WEST)) sh = RS_AW; }
  if (sh < 0) sh = def;
  rsConns(r, sh);
  r->st = withRailShape(r->st, sh);
  if (first || get(s, p) != r->st) {
    setBlock(s, n, p, r->st, 3, 512);
    for (int i = 0; i < r->nc; i++) {
      RailSt nb;
      if (rsGet(s, r->c[i], &nb)) { rsRemoveSoft(s, &nb); if (rsCanConnectTo(s, &nb, r)) rsConnectTo(s, n, &nb, r); }
    }
  }
  return r->st;
}
/* @ref Java: [BaseRailBlock:107-114] (no Lean model: linked directly) */
static BS railUpdateDir(St *s, int n, Pos p, BS st, int first) {   /* BaseRailBlock.updateDir */
  RailSt r; rsInit(&r, p, st);
  int sig = hasNeighborSignal(s, p);
  return rsPlace(s, n, &r, sig, first, railShape(st));
}
/* @ref Java: [BaseRailBlock:66-73] (no Lean model: linked directly) */
static BS railOnPlaceUpdate(St *s, int n, BS st, Pos p, int moved) {   /* BaseRailBlock.updateState(state, level, pos, movedByPiston) */
  st = railUpdateDir(s, n, p, st, 1);
  /* @java [ServerLevel:1198-1202] ServerLevel.neighborChanged(state, ...) -> FullNeighborUpdate (direct) */
  if (TY(st) != T_RAIL) addAndRun(s, n, uFull(p, st, TY(st), moved));   /* level.neighborChanged(state, pos, this, null, moved) */
  return st;
}
/* @ref Java: [BaseRailBlock:90-102] (no Lean model: linked directly) */
static int railShouldBeRemoved(St *s, Pos p, int sh) {
  if (!canSupportRigid(s, rel(p, D_DOWN, 1))) return 1;
  switch (sh) {
  case RS_AE: return !canSupportRigid(s, rel(p, D_EAST, 1));
  case RS_AW: return !canSupportRigid(s, rel(p, D_WEST, 1));
  case RS_AN: return !canSupportRigid(s, rel(p, D_NORTH, 1));
  case RS_AS: return !canSupportRigid(s, rel(p, D_SOUTH, 1));
  default: return 0;
  }
}
static int poweredRailSignal(St *s, Pos p, BS st, int fwd, int depth);
/* @ref Java: [PoweredRailBlock:98-118] (no Lean model: linked directly) */
static int sameRailWithPower(St *s, Pos q, int fwd, int depth, int dir, int t) {   /* PoweredRailBlock.isSameRailWithPower */
  BS b = get(s, q);
  if ((int)TY(b) != t) return 0;
  int my = railShape(b);
  if (dir == RS_EW && (my == RS_NS || my == RS_AN || my == RS_AS)) return 0;
  if (dir == RS_NS && (my == RS_EW || my == RS_AE || my == RS_AW)) return 0;
  if (!B1(b)) return 0;
  return hasNeighborSignal(s, q) ? 1 : poweredRailSignal(s, q, b, fwd, depth + 1);
}
/* @ref Java: [PoweredRailBlock:23-96] (no Lean model: linked directly) */
static int poweredRailSignal(St *s, Pos p, BS st, int fwd, int depth) {   /* PoweredRailBlock.findPoweredRailSignal */
  if (depth >= 8) return 0;
  Pos q = p; int below = 1, sh = railShape(st);
  switch (sh) {
  case RS_NS: q = rel(q, fwd ? D_SOUTH : D_NORTH, 1); break;
  case RS_EW: q = rel(q, fwd ? D_WEST : D_EAST, 1); break;
  case RS_AE: if (fwd) q = rel(q, D_WEST, 1); else { q = rel(rel(q, D_EAST, 1), D_UP, 1); below = 0; } sh = RS_EW; break;
  case RS_AW: if (fwd) { q = rel(rel(q, D_WEST, 1), D_UP, 1); below = 0; } else q = rel(q, D_EAST, 1); sh = RS_EW; break;
  case RS_AN: if (fwd) q = rel(q, D_SOUTH, 1); else { q = rel(rel(q, D_NORTH, 1), D_UP, 1); below = 0; } sh = RS_NS; break;
  case RS_AS: if (fwd) { q = rel(rel(q, D_SOUTH, 1), D_UP, 1); below = 0; } else q = rel(q, D_NORTH, 1); sh = RS_NS; break;
  }
  return sameRailWithPower(s, q, fwd, depth, sh, TY(st)) ? 1 : below && sameRailWithPower(s, rel(q, D_DOWN, 1), fwd, depth, sh, TY(st));
}
/* @ref Java: [BaseRailBlock:76-88] (no Lean model: linked directly) */
static void railNeighborChanged(St *s, int n, BS st, Pos p, int src, int moved) {   /* BaseRailBlock.neighborChanged */
  if (TY(get(s, p)) != TY(st)) return;
  /* @java [Level:268-271] Level.removeBlock(pos, movedByPiston) (direct) */
  if (railShouldBeRemoved(s, p, railShape(st))) { setBlock(s, n, p, AIR, 3 | (moved ? 64 : 0), 512); return; }   /* drop + removeBlock */
  /* @java [RailBlock:22-26] RailBlock.updateState (direct, 3 lines) */
  if (TY(st) == T_RAIL) {                                   /* RailBlock.updateState */
    RailSt r; rsInit(&r, p, st);
    if (signalSourceT(src) && rsCountPotential(s, &r) == 3) railUpdateDir(s, n, p, st, 0);
  /* @java [PoweredRailBlock:121-133] PoweredRailBlock.updateState (direct, 8 lines) */
  } else if (TY(st) == T_PRAIL || TY(st) == T_ARAIL) {     /* PoweredRailBlock.updateState */
    int was = B1(st);
    int should = hasNeighborSignal(s, p) || poweredRailSignal(s, p, st, 1, 0) || poweredRailSignal(s, p, st, 0, 0);
    if (should != was) {
      setBlock(s, n, p, RAILB(TY(st), railShape(st), should), 3, 512);
      updateNeighborsAt(s, n, rel(p, D_DOWN, 1), TY(st));
      if (isSlope(railShape(st))) updateNeighborsAt(s, n, rel(p, D_UP, 1), TY(st));
    }
  /* @java [BaseRailBlock:104-105] BaseRailBlock.updateState(state, level, pos, block): empty (detector rail) (direct) */
  }                                                         /* detector rail: BaseRailBlock.updateState(.., block) is empty */
}
/* @ref Java: [DetectorRailBlock:75-108] (no Lean model: linked directly) */
static void detectorCheckPressed(St *s, int n, Pos p, BS st) {   /* DetectorRailBlock.checkPressed */
  /* @java [BaseRailBlock:55-57] BaseRailBlock.canSurvive = canSupportRigidBlock(below) (direct) */
  if (!canSupportRigid(s, rel(p, D_DOWN, 1)) || TY(get(s, p)) != T_DRAIL) return;
  int was = B1(st);
  /* @java [DetectorRailBlock:79-82] shouldBePressed = minecarts in getSearchBB (direct) */
  int pressed = detectorMinecartIn(s, p);
#ifdef UM_FAKELEVEL
  /* test-only (tests/ent_test.c): the oracle's fake level stores setBlock without updates or scheduled ticks */
  if (pressed != was) writeCell(s, p, RAILB(T_DRAIL, railShape(st), pressed));
  return;
#endif
  if (pressed != was) {   /* [84-91] pressed && !was, [93-100] !pressed && was: same sequence with POWERED = pressed */
    BS ns = RAILB(T_DRAIL, railShape(st), pressed);
    setBlock(s, n, p, ns, 3, 512);
    /* @java [DetectorRailBlock:110-117] DetectorRailBlock.updatePowerToConnected (direct, 2 lines) */
    RailSt r; rsInit(&r, p, ns);                            /* updatePowerToConnected */
    for (int i = 0; i < r.nc; i++) { BS cs = get(s, r.c[i]); addAndRun(s, n, uFull(r.c[i], cs, btype(cs), 0)); }
    updateNeighborsAt(s, n, p, T_DRAIL);
    updateNeighborsAt(s, n, rel(p, D_DOWN, 1), T_DRAIL);
    /* setBlocksDirty: client render only */
  }
  /* @java [DetectorRailBlock:102-104] if pressed: scheduleTick(pos, this, 20) (direct) */
  if (pressed) scheduleTick(s, p, T_DRAIL, 20);
  /* @java [Level:1008-1024] Level.updateNeighbourForOutputSignal: comparators only (none in the model) (direct) */
  /* updateNeighbourForOutputSignal: acts on comparators only; none in the model */
}

/* Core_entities: entities (Entity.move, FallingBlockEntity, pistons vs entities) */
#include "ument.h"
/* ------------------------------------------------------------------ Tick */
/* @ref Lean: Tick.lean:12 blockTicksPhase | Java: [LevelTicks:81-91] */
static void blockTicksPhase(St *s, int n) {
  int64_t gt = s->gameTime;
  STick due[MAXTK]; int nd = 0, keep = 0;
  for (int i = 0; i < s->nticks; i++) {
    if (s->ticks[i].trigger <= gt) due[nd++] = s->ticks[i]; else s->ticks[keep++] = s->ticks[i];
  }
  for (int i = 0; i < nd; i++) if (due[i].trigger != gt) OOS(s);
  s->nticks = keep;
  for (int a = 1; a < nd; a++) {   /* stable sort by sub (prio = 0) */
    STick v = due[a]; int b = a - 1;
    while (b >= 0 && due[b].sub > v.sub) { due[b + 1] = due[b]; b--; }
    due[b + 1] = v;
  }
  for (int i = 0; i < nd; i++) blockTick(s, n, due[i].pos, due[i].type);
}
/* @ref Lean: Tick.lean:23 runBlockEvents | Java: [ServerLevel:1270-1295] */
static void runBlockEvents(St *s, int n) {
  for (;;) {
    if (n == 0) OOS(s);
    n--;
    if (s->nev == 0) return;
    BEvent e = s->ev[0];
    memmove(s->ev, s->ev + 1, sizeof(BEvent) * (s->nev - 1)); s->nev--;
    BS st = get(s, e.pos);
    /* @java [ServerLevel:1297-1300] doBlockEvent (Lean Tick.lean:22) */
    if (btype(st) == e.type) triggerEvent(s, n, st, e.pos, e.b0, e.b1);
  }
}
/* @ref Lean: Tick.lean:45 tickBlockEntities | Java: [Level:527-547] */
static void tickBlockEntities(St *s, int n) {
  s->tickingBE = 1;
  for (int i = 0; i < s->npend; i++) s->tickers[s->ntickers++] = s->pendingT[i];
  s->npend = 0;
  int cnt = s->ntickers, kept = 0;
  for (int i = 0; i < cnt; i++) {     /* tickers[] is not appended to while tickingBE */
    /* @java [LevelChunk:757-787] BoundTickingBlockEntity.tick (Lean Tick.lean:35, 8 lines) */
    int w = s->tickers[i];
    int id = s->wr[w];
    if (id < 0) continue;
    if (s->bes[id].removed) continue;
    BE *be = &s->bes[id];
    /* @java [LevelChunk:414-421] isTicking (Lean Tick.lean:39) */
    if (!be->removed && be->hasLevel && TY(get(s, be->pos)) == T_MOVING) beTick(s, n, id);
    s->tickers[kept++] = w;
  }
  s->ntickers = kept;
  s->tickingBE = 0;
}
/* @ref Lean: Tick.lean:61 serverTick | Java: [ServerLevel:363-478] */
static void serverTick(St *s, int n) {
  s->handling = 1; s->gameTime++;
  blockTicksPhase(s, n);
  runBlockEvents(s, n);
  s->handling = 0;
  /* @java [ServerLevel:436-457] entity phase (emptyTime < 300 assumed: always ticking) (direct) */
  if (s->nent) entityPhase(s, n);
  tickBlockEntities(s, n);
  if (s->nent != s->nlive) entCompact(s);   /* C-only: drop removed entities (order kept) */
}
#endif
