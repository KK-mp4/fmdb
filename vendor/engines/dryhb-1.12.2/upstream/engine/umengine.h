/* umengine.h: MC 1.12.2 block engine (MC1.12/Core_tnt). Transcription of the vanilla 1.12.2 code (refs [Class:lines] are lines
   of ai/Other_MC_version/src_1_12, a carpet MCP source: carpet code ignored, carpet settings at default, see ../SPEC.md).
   NOT derived from the 26.3 engine: 1.12 has recursive depth-first neighbour updates, no shape updates, observers through
   observedNeighborChanged, NextTickListEntry ticks, double-buffered block events, World tile-entity lists.
   Checked against the real game code by oracle/WSim.java (tests/wsim_check.py).

   Box: the world is a fixed grid of BX x BY x BZ cells (x fastest, then z, then y) at origin (ox, oy, oz); writes must keep
   MG cells to the box faces (else 254). Positions outside the build height y in [0, 255] read as air, as in World. */
#ifndef UMENGINE_H
#define UMENGINE_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <math.h>

/* ------------------------------------------------------------------ directions [EnumFacing] */
enum { D_DOWN, D_UP, D_NORTH, D_SOUTH, D_WEST, D_EAST };
static const char *DSTR[6] = {"down", "up", "north", "south", "west", "east"};
static const int DX[6] = {0, 0, 0, 0, -1, 1}, DY[6] = {-1, 1, 0, 0, 0, 0}, DZ[6] = {0, 0, -1, 1, 0, 0};
static const int AXIS[6] = {1, 1, 2, 2, 0, 0};                 /* x=0 y=1 z=2 */
/* @ref C-only [H]: EnumFacing.getOpposite as index xor 1 (D U N S W E order) */
static inline int opp(int d) { return d ^ 1; }
/* notifyNeighborsOfStateChange / updateObservingBlocksAt order W E D U N S [World:557-562,595-600] */
static const uint8_t NB_ORDER[6] = {D_WEST, D_EAST, D_DOWN, D_UP, D_NORTH, D_SOUTH};
/* getStrongPower(pos) order D U N S W E [World:3243-3293] = EnumFacing.values() */

typedef struct { int32_t x, y, z; } P3;
typedef int32_t Pos;
#ifndef BX
#define BX 64
#endif
#ifndef BY
#define BY 64
#endif
#ifndef BZ
#define BZ 64
#endif
#define MG 6
#define NCELL ((long)BX * BY * BZ)
static const int32_t OFF[6] = {-(BX * BZ), BX * BZ, -BX, BX, -1, 1};
/* @ref C-only [H]: BlockPos.offset(dir, k) on grid indices */
static inline Pos rel(Pos p, int d, int k) { return p + k * OFF[d]; }

/* ------------------------------------------------------------------ block states */
enum { T_AIR, T_SANDSTONE, T_GLASS, T_TERRA, T_RSB, T_SLIME, T_OBS, T_NOTE, T_LAMP, T_LITLAMP, T_PISTON, T_STICKY, T_HEAD,
       T_MOVING, T_TRAP, T_OBSID,
       /* milestone 2 blocks */
       T_SAND, T_ANVIL, T_SLAB, T_DSLAB, T_GATE, T_WALL, T_RAIL, T_PRAIL, T_ARAIL, T_DRAIL, T_TNT, T_LEAVES, NTYPES };
static const char *TNAME[NTYPES] = {"air", "sandstone", "glass", "cyan_glazed_terracotta", "redstone_block", "slime", "observer",
  "noteblock", "redstone_lamp", "lit_redstone_lamp", "piston", "sticky_piston", "piston_head", "piston_extension", "iron_trapdoor",
  "obsidian", "sand", "anvil", "wooden_slab", "double_wooden_slab", "fence_gate", "cobblestone_wall", "rail", "golden_rail",
  "activator_rail", "detector_rail", "tnt", "leaves"};
/* BS = packed IBlockState (equality == Java state identity): type 5 | facing 3 | b1 | b2 | b3 | x 9.
   piston: b1 extended. head: b1 short, b2 sticky type. moving: b2 sticky type. observer: b1 powered. trapdoor: b1 open, b2 top.
   The Block is TY (piston and sticky piston are different Blocks, as are the two lamps). */
typedef uint32_t BS;
#define TY(b) ((int)((b) & 31u))
#define FA(b) ((int)(((b) >> 5) & 7u))
#define B1(b) ((int)(((b) >> 8) & 1u))
#define B2(b) ((int)(((b) >> 9) & 1u))
#define B3(b) ((int)(((b) >> 10) & 1u))
#define XV(b) ((int)(((b) >> 12) & 511u))
/* @ref C-only [H]: packs a block state in 32 bits (type 5 | facing 3 | 3 booleans | 9-bit field); injective, so BS == BS is state identity */
static inline BS mk(int t, int f, int b1, int b2, int b3) { return (BS)t | (BS)f << 5 | (BS)b1 << 8 | (BS)b2 << 9 | (BS)b3 << 10; }
/* @ref C-only [H]: mk with the 9-bit field */
static inline BS mkx(int t, int f, int b1, int b2, int b3, int x) { return mk(t, f, b1, b2, b3) | (BS)x << 12; }
/* @ref C-only [H]: sets the first boolean property of a packed state */
static inline BS setB1(BS b, int v) { return (b & ~(1u << 8)) | (BS)(v != 0) << 8; }
#define AIR ((BS)T_AIR)
/* @ref C-only [H]: packs piston / sticky_piston[facing, extended] */
static inline BS PISTONB(int sticky, int f, int ext) { return mk(sticky ? T_STICKY : T_PISTON, f, ext, 0, 0); }
/* @ref C-only [H]: packs piston_head[facing, short, type] */
static inline BS HEADB(int sticky, int f, int sh) { return mk(T_HEAD, f, sh, sticky, 0); }
/* @ref C-only [H]: packs piston_extension[facing, type] */
static inline BS MOVINGB(int sticky, int f) { return mk(T_MOVING, f, 0, sticky, 0); }
/* @ref C-only [H]: packs observer[facing, powered] */
static inline BS OBSB(int f, int pw) { return mk(T_OBS, f, pw, 0, 0); }
/* @ref C-only [H]: packs iron_trapdoor[facing, half, open] */
static inline BS TRAPB(int f, int top, int open) { return mk(T_TRAP, f, open, top, 0); }
/* @ref C-only [H]: Block is piston or sticky piston */
static inline int isPistonT(int t) { return t == T_PISTON || t == T_STICKY; }
#define TF(b) ((b) ? "true" : "false")
/* EnumRailDirection [BlockRailBase:209-218] */
enum { RS_NS, RS_EW, RS_AE, RS_AW, RS_AN, RS_AS, RS_SE, RS_SW, RS_NW, RS_NE };
static const char *RSSTR[10] = {"north_south", "east_west", "ascending_east", "ascending_west", "ascending_north", "ascending_south",
  "south_east", "south_west", "north_west", "north_east"};
/* @ref C-only [H]: Block is one of the four rails */
static inline int isRailT(int t) { return t == T_RAIL || t == T_PRAIL || t == T_ARAIL || t == T_DRAIL; }
/* @ref C-only [H]: packs a rail state [shape, powered] */
static inline BS RAILB(int t, int sh, int pw) { return mkx(t, 0, pw, 0, 0, sh); }
/* @ref C-only [H]: sets the rail shape of a packed state */
static inline BS withShape(BS b, int sh) { return (b & ~((BS)511 << 12)) | (BS)sh << 12; }
/* @ref Java: [BlockRailBase:240-243] (no Lean model: linked directly) */
static inline int isAscending(int sh) { return sh >= RS_AE && sh <= RS_AS; }
/* @ref C-only [H]: packs fence_gate[facing, in_wall, open, powered] */
static inline BS GATEB(int f, int open, int pw, int inWall) { return mk(T_GATE, f, pw, open, inWall); }   /* b1 powered, b2 open, b3 in_wall */
/* @ref C-only [H]: packs cobblestone_wall[up, n, e, s, w] (stored state may carry actual properties) */
static inline BS WALLB(int up, int n, int e, int so, int w) { return mkx(T_WALL, 0, up, 0, 0, n | e << 1 | so << 2 | w << 3); }
/* @ref C-only [H]: packs leaves[check_decay, decayable] (variant oak) */
static inline BS LEAVESB(int check, int decayable) { return mk(T_LEAVES, 0, check, decayable, 0); }
/* state string as WSim prints it: registry path, then properties sorted by name */
/* @ref C-only [H]: state string exactly as oracle/WSim prints it (registry path + sorted properties) */
static void bsStr(BS b, char *o) {
  int t = TY(b); const char *n = TNAME[t], *f = DSTR[FA(b)];
  switch (t) {
    case T_SANDSTONE: sprintf(o, "%s type=sandstone", n); break;
    case T_TERRA: sprintf(o, "%s facing=%s", n, f); break;
    case T_OBS: sprintf(o, "%s facing=%s powered=%s", n, f, TF(B1(b))); break;
    case T_PISTON: case T_STICKY: sprintf(o, "%s extended=%s facing=%s", n, TF(B1(b)), f); break;
    case T_HEAD: sprintf(o, "%s facing=%s short=%s type=%s", n, f, TF(B1(b)), B2(b) ? "sticky" : "normal"); break;
    case T_MOVING: sprintf(o, "%s facing=%s type=%s", n, f, B2(b) ? "sticky" : "normal"); break;
    case T_TRAP: sprintf(o, "%s facing=%s half=%s open=%s", n, f, B2(b) ? "top" : "bottom", TF(B1(b))); break;
    case T_SAND: sprintf(o, "sand variant=sand"); break;
    case T_ANVIL: sprintf(o, "anvil damage=0 facing=%s", f); break;
    case T_SLAB: sprintf(o, "wooden_slab half=%s variant=oak", B2(b) ? "top" : "bottom"); break;
    case T_DSLAB: sprintf(o, "double_wooden_slab variant=oak"); break;
    case T_GATE: sprintf(o, "fence_gate facing=%s in_wall=%s open=%s powered=%s", f, TF(B3(b)), TF(B2(b)), TF(B1(b))); break;
    case T_WALL: sprintf(o, "cobblestone_wall east=%s north=%s south=%s up=%s variant=cobblestone west=%s", TF(XV(b) & 2), TF(XV(b) & 1),
                         TF(XV(b) & 4), TF(B1(b)), TF(XV(b) & 8)); break;
    case T_RAIL: sprintf(o, "rail shape=%s", RSSTR[XV(b)]); break;
    case T_PRAIL: case T_ARAIL: case T_DRAIL: sprintf(o, "%s powered=%s shape=%s", n, TF(B1(b)), RSSTR[XV(b)]); break;
    case T_TNT: sprintf(o, "tnt explode=false"); break;
    case T_LEAVES: sprintf(o, "leaves check_decay=%s decayable=%s variant=oak", TF(B1(b)), TF(B2(b))); break;
    default: sprintf(o, "%s", n);
  }
}

/* Block facts read from the 1.12.2 jar (oracle/DumpProps.java) */
/* @ref Java: [Block:377] (no Lean model: linked directly) */
static inline int isNormalCube(BS b) {          /* Block.isNormalCube [Block:377] */
  int t = TY(b);
  return t == T_SANDSTONE || t == T_TERRA || t == T_SLIME || t == T_NOTE || t == T_LAMP || t == T_LITLAMP || t == T_OBSID
      || t == T_SAND || t == T_DSLAB;
}
enum { PR_NORMAL, PR_DESTROY, PR_BLOCK, PR_IGNORE, PR_PUSH_ONLY };
/* @ref Java: [BlockPistonBase:432-440] (no Lean model: linked directly) */
static inline int pushReaction(BS b) {          /* getPushReaction (material / overrides) */
  int t = TY(b);
  if (isPistonT(t) || t == T_HEAD || t == T_MOVING || t == T_ANVIL) return PR_BLOCK;
  if (t == T_TERRA) return PR_PUSH_ONLY;
  if (t == T_LEAVES) return PR_DESTROY;
  return PR_NORMAL;
}
/* isTopSolid (DumpProps "top") */
/* @ref Java: [Block:161-165] (no Lean model: linked directly) */
static inline int isTopSolid(BS b) {
  switch (TY(b)) {
    case T_SANDSTONE: case T_TERRA: case T_RSB: case T_SLIME: case T_OBS: case T_NOTE: case T_LAMP: case T_LITLAMP: case T_OBSID:
    case T_SAND: case T_DSLAB: return 1;
    case T_PISTON: case T_STICKY: return !B1(b) || FA(b) == D_DOWN;          /* [BlockPistonBase:111-114] */
    case T_HEAD: return FA(b) == D_UP;                                        /* [BlockPistonExtension:113-116] */
    case T_SLAB: return B2(b);                                                /* top half */
    default: return 0;
  }
}
enum { FS_SOLID, FS_UNDEF, FS_MPOLE, FS_MPOLE_THICK, FS_CENTER_BIG };
/* @ref C-only [H]: EnumFacing.rotateY on horizontal directions */
static inline int rotY(int d) { return d == D_NORTH ? D_EAST : d == D_EAST ? D_SOUTH : d == D_SOUTH ? D_WEST : D_NORTH; }
/* @ref Java: [BlockFenceGate:262-268] (no Lean model: linked directly) */
static int faceShape(BS b, int face) {   /* getBlockFaceShape */
  switch (TY(b)) {
    case T_AIR: case T_MOVING: case T_ANVIL: case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL: return FS_UNDEF;
    case T_PISTON: case T_STICKY: return FA(b) != opp(face) && B1(b) ? FS_UNDEF : FS_SOLID;
    case T_HEAD: return face == FA(b) ? FS_SOLID : FS_UNDEF;
    case T_TRAP: return ((face == D_UP && B2(b)) || (face == D_DOWN && !B2(b))) && !B1(b) ? FS_SOLID : FS_UNDEF;
    case T_SLAB: return (face == D_UP && B2(b)) || (face == D_DOWN && !B2(b)) ? FS_SOLID : FS_UNDEF;
    case T_GATE: return face >= D_NORTH ? (AXIS[FA(b)] == AXIS[rotY(face)] ? FS_MPOLE : FS_UNDEF) : FS_UNDEF;
    case T_WALL: return face >= D_NORTH ? FS_MPOLE_THICK : FS_CENTER_BIG;
    default: return FS_SOLID;
  }
}
/* note instrument id of the block below (TileEntityNote.triggerNote material test [TileEntityNote:44-95]; DumpProps "note") */
/* @ref Java: [TileEntityNote:44-95] (no Lean model: linked directly) */
static inline int noteIdOf(BS b) {
  switch (TY(b)) { case T_SANDSTONE: case T_TERRA: case T_OBS: case T_OBSID: case T_WALL: return 1; case T_SAND: return 2;
                   case T_GLASS: return 3; case T_NOTE: case T_SLAB: case T_DSLAB: case T_GATE: return 4; default: return 0; }
}
/* @ref Java: [Block:476-479] (no Lean model: linked directly) */
static inline int hasTileEntity(int t) { return t == T_NOTE || t == T_MOVING; }   /* Block.hasTileEntity (ITileEntityProvider) */
/* @ref Java: [Block:839-842] (no Lean model: linked directly) */
static inline int canProvidePowerT(int t) { return t == T_RSB || t == T_OBS || t == T_DRAIL; }
/* getWeakPower / getStrongPower (side = direction from the asking block to this one) */
/* @ref Java: [BlockObserver:145-148] (no Lean model: linked directly) */
static inline int weakPower(BS b, int side) {
  int t = TY(b);
  if (t == T_RSB) return 15;                                                    /* [BlockCompressedPowered:27-30] */
  if (t == T_OBS) return B1(b) && FA(b) == side ? 15 : 0;                       /* [BlockObserver:145-148] */
  if (t == T_DRAIL) return B1(b) ? 15 : 0;                                      /* [BlockRailDetector:97-100] */
  return 0;
}
/* @ref Java: [BlockObserver:136-139] (no Lean model: linked directly) */
static inline int strongPower(BS b, int side) {
  if (TY(b) == T_OBS) return weakPower(b, side);                                /* [BlockObserver:136-139] */
  if (TY(b) == T_DRAIL) return B1(b) && side == D_UP ? 15 : 0;                  /* [BlockRailDetector:106-116] */
  return 0;
}

/* ------------------------------------------------------------------ state */
#define MAXTK 4096
#define MAXEV 1024
#ifndef MAXTE
#define MAXTE (1 << 16)
#endif
#ifndef MAXLIST
#define MAXLIST 8192
#endif
#define MAXL 64
#ifndef MAXDEPTH
#define MAXDEPTH 4000      /* recursion depth of nested updates; deeper -> 253 (Java would overflow its stack: out of scope) */
#endif

enum { TE_PISTON = 1, TE_NOTE = 2 };
/* TileEntity: TileEntityPiston [TileEntityPiston:29-49] or TileEntityNote [TileEntityNote] (note, previousRedstoneState) */
typedef struct {
  Pos pos; uint8_t kind, invalid, hasWorld;
  BS state; uint8_t facing, extending, source; float progress, lastProgress; int64_t lastTicked;
  uint8_t note, prevPowered;
} TE;
/* NextTickListEntry [NextTickListEntry:8-91] */
typedef struct { Pos pos; uint8_t blk; int64_t time; int32_t prio; int64_t id; } NTE;
/* BlockEventData [BlockEventData] */
typedef struct { Pos pos; uint8_t blk; int32_t id, param; } BEv;
typedef struct { BS bs; int32_t te; } Cell;   /* world + chunk TE map (TE index or -1) */

#include "ument_types.h"

typedef struct {
  Cell cell[NCELL];
  uint8_t touched[NCELL];
  int32_t tlist[NCELL]; int ntl;
  int32_t ox, oy, oz;
  int64_t totalTime;
  NTE pend[MAXTK]; int npend;                  /* pendingTickListEntriesTreeSet / HashSet (same content) */
  NTE thisTick[MAXTK]; int nthis;              /* pendingTickListEntriesThisTick */
  int64_t tickIds;                             /* NextTickListEntry.nextTickEntryID (per run: only relative order matters) */
  BEv ev[2][MAXEV]; int nev[2]; int evCur;     /* blockEventQueue, blockEventCacheIndex */
  TE tes[MAXTE]; int ntes;                     /* TE objects, never reused within a run */
  int32_t loaded[MAXLIST]; int nloaded;        /* World.loadedTileEntityList */
  int32_t tickable[MAXLIST]; int ntickable;    /* World.tickableTileEntities */
  int32_t added[MAXLIST]; int nadded;          /* World.addedTileEntityList */
  int processing;                              /* World.processingLoadedTiles */
  int depth;
  ENT_STATE_FIELDS
  jmp_buf jb;
} St;

static const char *OOSWHY = "";
#define OOS(s) longjmp((s)->jb, 253)
#define OOSW(s, why) (OOSWHY = (why), longjmp((s)->jb, 253))
#define OVF(s) longjmp((s)->jb, 254)

/* @ref C-only [H]: grid index -> absolute BlockPos */
static inline P3 toP3(St *s, Pos i) { P3 q = {i % BX + s->ox, i / (BX * BZ) + s->oy, (i / BX) % BZ + s->oz}; return q; }
/* @ref C-only [H]: cell keeps MG cells to the box faces */
static inline int inner(Pos i) {
  int x = i % BX, z = (i / BX) % BZ, y = i / (BX * BZ);
  return x >= MG && x < BX - MG && z >= MG && z < BZ - MG && y >= MG && y < BY - MG;
}
/* @ref C-only [H]: absolute BlockPos -> grid index (outside the box -> 254) */
static inline Pos toIx(St *s, P3 p) {
  long x = p.x - s->ox, y = p.y - s->oy, z = p.z - s->oz;
  if (x < 0 || x >= BX || y < 0 || y >= BY || z < 0 || z >= BZ) OVF(s);
  return (Pos)((y * BZ + z) * BX + x);
}
/* @ref C-only [H]: world y of a grid index */
static inline int worldY(St *s, Pos p) { return p / (BX * BZ) + s->oy; }
/* @ref Java: [World:264-267] (no Lean model: linked directly) */
static inline int validPos(St *s, Pos p) { int y = worldY(s, p); return y >= 0 && y < 256; }   /* !isOutsideBuildHeight [World:264-267] */
/* @ref C-only [H]: cell write access; records touched cells; a write outside the inner box region -> 254 */
static inline Cell *cmut(St *s, Pos p) {
  if (!s->touched[p]) { if (!inner(p)) OVF(s); s->touched[p] = 1; s->tlist[s->ntl++] = p; }
  return &s->cell[p];
}
/* @ref Java: [World:996-1010] (no Lean model: linked directly) */
static inline BS get(St *s, Pos p) { return validPos(s, p) ? s->cell[p].bs : AIR; }   /* World.getBlockState [World:996-1010] */
/* @ref C-only [H]: silent cell write (start states; the engine writes through setBlockState) */
static inline void writeCell(St *s, Pos p, BS v) { cmut(s, p)->bs = v; }
/* @ref C-only [H]: chunk tile-entity map lookup */
static inline int teAt(St *s, Pos p) { return s->cell[p].te; }
/* @ref C-only [H]: chunk tile-entity map write */
static inline void teSet(St *s, Pos p, int id) { cmut(s, p)->te = id; }

/* ------------------------------------------------------------------ redstone power [World:3230-3358] */
/* @ref Java: [World:3243-3293] (no Lean model: linked directly) */
static int getStrongPowerAt(St *s, Pos p) {     /* World.getStrongPower(pos): D U N S W E, stop at 15 */
  int m = 0;
  for (int d = 0; d < 6; d++) { int v = strongPower(get(s, rel(p, d, 1)), d); if (v > m) m = v; if (m >= 15) return m; }
  return m;
}
/* @ref Java: [World:3300-3304] (no Lean model: linked directly) */
static int getRedstonePower(St *s, Pos p, int face) {
  BS b = get(s, p);
  return isNormalCube(b) ? getStrongPowerAt(s, p) : weakPower(b, face);
}
/* @ref Java: [World:3295-3298] (no Lean model: linked directly) */
static inline int isSidePowered(St *s, Pos p, int side) { return getRedstonePower(s, p, side) > 0; }
/* @ref Java: [World:3306-3332] (no Lean model: linked directly) */
static int isBlockPowered(St *s, Pos p) {
  for (int d = 0; d < 6; d++) if (getRedstonePower(s, rel(p, d, 1), d) > 0) return 1;
  return 0;
}

/* ------------------------------------------------------------------ forward declarations */
static int setBlockState(St *s, Pos p, BS st, int flags);
static void neighborChanged(St *s, Pos p, int blk, Pos from);
static void notifyNeighbors(St *s, Pos p, int blk, int observers);
static void notifyNeighborsExcept(St *s, Pos p, int blk, int skip);
static void updateObservingBlocksAt(St *s, Pos p, int blk);
static int getTileEntity(St *s, Pos p);
static void removeTileEntity(St *s, Pos p);
static void setTileEntity(St *s, Pos p, int te);
static void scheduleUpdate(St *s, Pos p, int blk, int delay);
static int isUpdateScheduled(St *s, Pos p, int blk);
static void addBlockEvent(St *s, Pos p, int blk, int id, int param);
static void blockTickDispatch(St *s, Pos p, BS st);
static void entityPhase(St *s);
static void pistonMoveEntities(St *s, int te, float f);
static void fallingBlockSpawn(St *s, Pos p, BS st);
static void tntPrimeAt(St *s, Pos p);
/* @ref C-only [H]: update recursion depth counter (deeper than MAXDEPTH -> 253: Java would overflow its stack) */
static inline void enter(St *s) { if (++s->depth > MAXDEPTH) OOSW(s, "update depth"); }
/* @ref C-only [H]: decrements the recursion depth counter */
static inline void leave(St *s) { s->depth--; }

/* ------------------------------------------------------------------ tile entities [World:1917-1949, 2380-2486; Chunk:867-938] */
/* @ref C-only [H]: allocates a tile entity record (never reused in a run) */
static int newTE(St *s, int kind, Pos p) {
  if (s->ntes >= MAXTE) OVF(s);
  TE *t = &s->tes[s->ntes]; memset(t, 0, sizeof *t); t->kind = (uint8_t)kind; t->pos = p;
  return s->ntes++;
}
/* @ref C-only [H]: BlockPistonMoving.createTilePiston (new TileEntityPiston) */
static int newPistonTE(St *s, BS state, int facing, int extending, int source) {   /* BlockPistonMoving.createTilePiston */
  int id = newTE(s, TE_PISTON, 0); TE *t = &s->tes[id];
  t->state = state; t->facing = (uint8_t)facing; t->extending = (uint8_t)extending; t->source = (uint8_t)source;
  return id;
}
/* @ref C-only [H]: ArrayList.add with fixed capacity */
static void listAdd(St *s, int32_t *l, int *n, int v) { if (*n >= MAXLIST) OVF(s); l[(*n)++] = v; }
/* @ref C-only [H]: ArrayList.remove(Object): first occurrence */
static int listRemove(int32_t *l, int *n, int v) {   /* ArrayList.remove(Object): first occurrence */
  for (int i = 0; i < *n; i++) if (l[i] == v) { memmove(l + i, l + i + 1, (size_t)(*n - i - 1) * sizeof *l); (*n)--; return 1; }
  return 0;
}
/* @ref C-only [H]: ArrayList.contains */
static int listHas(const int32_t *l, int n, int v) { for (int i = 0; i < n; i++) if (l[i] == v) return 1; return 0; }
/* @ref Java: [World:2410-2423] (no Lean model: linked directly) */
static int pendingTEAt(St *s, Pos p) {          /* getPendingTileEntityAt [World:2410-2423] */
  for (int i = 0; i < s->nadded; i++) { TE *t = &s->tes[s->added[i]]; if (!t->invalid && t->pos == p) return s->added[i]; }
  return -1;
}
/* @ref Java: [World:1917-1934] (no Lean model: linked directly) */
static void worldAddTE(St *s, int id) {         /* World.addTileEntity [World:1917-1934]: ArrayList.add */
  listAdd(s, s->loaded, &s->nloaded, id);
  if (s->tes[id].kind == TE_PISTON) listAdd(s, s->tickable, &s->ntickable, id);   /* ITickable: only TileEntityPiston */
}
/* @ref Java: [Chunk:910-925] (no Lean model: linked directly) */
static void chunkAddTE(St *s, Pos p, int id) {  /* Chunk.addTileEntity(pos, te) [Chunk:910-925] */
  TE *t = &s->tes[id]; t->hasWorld = 1; t->pos = p;
  if (hasTileEntity(TY(get(s, p)))) {
    int old = teAt(s, p); if (old >= 0) s->tes[old].invalid = 1;
    t->invalid = 0; teSet(s, p, id);
  }
}
/* @ref Java: [Chunk:927-938] (no Lean model: linked directly) */
static void chunkRemoveTE(St *s, Pos p) {       /* Chunk.removeTileEntity [Chunk:927-938] */
  int old = teAt(s, p);
  if (old >= 0) { teSet(s, p, -1); s->tes[old].invalid = 1; }
}
enum { CR_IMMEDIATE, CR_CHECK };
/* @ref Java: [Chunk:875-898] (no Lean model: linked directly) */
static int chunkGetTE(St *s, Pos p, int mode) { /* Chunk.getTileEntity [Chunk:875-898] */
  int id = teAt(s, p);
  if (id < 0) {
    if (mode == CR_IMMEDIATE) {
      if (TY(get(s, p)) == T_NOTE) { id = newTE(s, TE_NOTE, p); setTileEntity(s, p, id); }   /* createNewTileEntity: note only */
    }
  } else if (s->tes[id].invalid) { teSet(s, p, -1); return -1; }
  return id;
}
/* @ref Java: [World:2380-2407] (no Lean model: linked directly) */
static int getTileEntity(St *s, Pos p) {        /* World.getTileEntity [World:2380-2407] */
  if (!validPos(s, p)) return -1;
  int id = -1;
  if (s->processing) id = pendingTEAt(s, p);
  if (id < 0) id = chunkGetTE(s, p, CR_IMMEDIATE);
  if (id < 0) id = pendingTEAt(s, p);
  return id;
}
/* @ref Java: [World:2425-2456] (no Lean model: linked directly) */
static void setTileEntity(St *s, Pos p, int id) {   /* World.setTileEntity [World:2425-2456] */
  if (!validPos(s, p) || id < 0 || s->tes[id].invalid) return;
  if (s->processing) {
    s->tes[id].pos = p;
    for (int i = 0; i < s->nadded; ) {
      TE *t = &s->tes[s->added[i]];
      if (t->pos == p) { t->invalid = 1; memmove(s->added + i, s->added + i + 1, (size_t)(s->nadded - i - 1) * sizeof *s->added); s->nadded--; }
      else i++;
    }
    listAdd(s, s->added, &s->nadded, id);
  } else {
    chunkAddTE(s, p, id);
    worldAddTE(s, id);
  }
}
/* @ref Java: [World:2458-2478] (no Lean model: linked directly) */
static void removeTileEntity(St *s, Pos p) {    /* World.removeTileEntity [World:2458-2478] */
  int id = getTileEntity(s, p);
  if (id >= 0 && s->processing) {
    s->tes[id].invalid = 1; listRemove(s->added, &s->nadded, id);
  } else {
    if (id >= 0) { listRemove(s->added, &s->nadded, id); listRemove(s->loaded, &s->nloaded, id); listRemove(s->tickable, &s->ntickable, id); }
    chunkRemoveTE(s, p);
  }
}

/* ------------------------------------------------------------------ scheduled ticks [WorldServer:702-771, 895-985] */
/* @ref Java: [WorldServer:702-712] (no Lean model: linked directly) */
static int isUpdateScheduled(St *s, Pos p, int blk) {
  for (int i = 0; i < s->npend; i++) if (s->pend[i].pos == p && s->pend[i].blk == blk) return 1;
  return 0;
}
/* @ref Java: [WorldServer:714-771] (no Lean model: linked directly) */
static void scheduleUpdate(St *s, Pos p, int blk, int delay) {   /* updateBlockTick(pos, block, delay, 0) */
  if (!validPos(s, p)) return;                                     /* isBlockLoaded */
  if (isUpdateScheduled(s, p, blk)) { s->tickIds++; return; }      /* the entry got an id anyway */
  if (s->npend >= MAXTK) OVF(s);
  NTE e = {p, (uint8_t)blk, delay + s->totalTime, 0, s->tickIds++};
  s->pend[s->npend++] = e;
}
/* @ref Java: [NextTickListEntry:59-81] (no Lean model: linked directly) */
static int nteLess(const NTE *a, const NTE *b) {   /* compareTo [NextTickListEntry:59-81] */
  if (a->time != b->time) return a->time < b->time;
  if (a->prio != b->prio) return a->prio < b->prio;
  return a->id < b->id;
}
/* @ref Java: [WorldServer:895-985] (no Lean model: linked directly) */
static void tickUpdates(St *s) {
  int n = s->npend; if (n > 65536) n = 65536;
  s->nthis = 0;
  for (int j = 0; j < n; j++) {
    int f = 0; for (int i = 1; i < s->npend; i++) if (nteLess(&s->pend[i], &s->pend[f])) f = i;   /* TreeSet.first() */
    if (s->pend[f].time > s->totalTime) break;
    s->thisTick[s->nthis++] = s->pend[f];
    s->pend[f] = s->pend[--s->npend];
  }
  for (int i = 0; i < s->nthis; i++) {
    NTE e = s->thisTick[i];
    if (validPos(s, e.pos)) {                                      /* isAreaLoaded(pos, pos) */
      BS st = get(s, e.pos);
      if (TY(st) != T_AIR && TY(st) == e.blk) blockTickDispatch(s, e.pos, st);
    } else scheduleUpdate(s, e.pos, e.blk, 0);
  }
  s->nthis = 0;
}

/* ------------------------------------------------------------------ block events [WorldServer:1459-1516] */
/* @ref Java: [WorldServer:1459-1473] (no Lean model: linked directly) */
static void addBlockEvent(St *s, Pos p, int blk, int id, int param) {
  int c = s->evCur;
  for (int i = 0; i < s->nev[c]; i++) { BEv *e = &s->ev[c][i]; if (e->pos == p && e->id == id && e->param == param && e->blk == blk) return; }
  if (s->nev[c] >= MAXEV) OVF(s);
  BEv e = {p, (uint8_t)blk, id, param}; s->ev[c][s->nev[c]++] = e;
}
static int eventReceived(St *s, Pos p, BS st, int id, int param);
/* @ref Java: [WorldServer:1475-1505] (no Lean model: linked directly) */
static void sendQueuedBlockEvents(St *s) {
  while (s->nev[s->evCur] > 0) {
    int i = s->evCur; s->evCur ^= 1;
    for (int k = 0; k < s->nev[i]; k++) {
      BEv e = s->ev[i][k];
      BS st = get(s, e.pos);
      if (TY(st) == e.blk) eventReceived(s, e.pos, st, e.id, e.param);    /* fireBlockEvent */
    }
    s->nev[i] = 0;
  }
}

/* ------------------------------------------------------------------ setBlockState [World:387-455; Chunk:567-713] */
static void breakBlock(St *s, Pos p, BS old);
static void onBlockAdded(St *s, Pos p, BS st);
/* @ref Java: [World:387-455] (no Lean model: linked directly) */
static int setBlockState(St *s, Pos p, BS st, int flags) {
  if (!validPos(s, p)) return 0;
  BS old = get(s, p);
  if (old == st) return 0;                                          /* Chunk: same state -> null */
  writeCell(s, p, st);
  int ob = TY(old), nb = TY(st);
  if (ob != nb) breakBlock(s, p, old);                              /* block1.breakBlock [Chunk:617-627] */
  if (TY(get(s, p)) != nb) return 0;                                /* [Chunk:629-632] */
  if (hasTileEntity(ob)) (void)chunkGetTE(s, p, CR_CHECK);           /* updateContainingBlockInfo lookup [Chunk:664-672] */
  if (ob != nb) onBlockAdded(s, p, st);                             /* [Chunk:675-678] */
  if (hasTileEntity(nb)) {                                          /* [Chunk:680-704] */
    int t = chunkGetTE(s, p, CR_CHECK);
    if (t < 0 && nb == T_NOTE) { t = newTE(s, TE_NOTE, p); setTileEntity(s, p, t); }   /* moving piston: createNewTileEntity null */
  }
  if (flags & 1) notifyNeighbors(s, p, ob, 1);                      /* old block [World:437-445] */
  else if (!(flags & 16)) updateObservingBlocksAt(s, p, nb);        /* [World:447-450] */
  return 1;
}
/* @ref Java: [World:457-460] (no Lean model: linked directly) */
static inline int setBlockToAir(St *s, Pos p) { return setBlockState(s, p, AIR, 3); }
/* @ref Java: [World:576-606] (no Lean model: linked directly) */
static void notifyNeighbors(St *s, Pos p, int blk, int observers) {   /* notifyNeighborsOfStateChange [World:576-606] */
  for (int i = 0; i < 6; i++) neighborChanged(s, rel(p, NB_ORDER[i], 1), blk, p);
  if (observers) updateObservingBlocksAt(s, p, blk);
}
/* @ref Java: [World:608-677] (no Lean model: linked directly) */
static void notifyNeighborsExcept(St *s, Pos p, int blk, int skip) {   /* notifyNeighborsOfStateExcept [World:608-677] */
  for (int i = 0; i < 6; i++) if (NB_ORDER[i] != skip) neighborChanged(s, rel(p, NB_ORDER[i], 1), blk, p);
}
static void observedNeighborChanged(St *s, Pos p, int blk, Pos from);
/* @ref Java: [World:555-563] (no Lean model: linked directly) */
static void updateObservingBlocksAt(St *s, Pos p, int blk) {   /* [World:555-563] */
  for (int i = 0; i < 6; i++) observedNeighborChanged(s, rel(p, NB_ORDER[i], 1), blk, p);
}

/* ------------------------------------------------------------------ pistons */
/* @ref Java: [BlockPistonBase:263-297] (no Lean model: linked directly) */
static int shouldBeExtended(St *s, Pos p, int f) {   /* [BlockPistonBase:263-297] (quasiConnectivity default true) */
  for (int d = 0; d < 6; d++) if (d != f && isSidePowered(s, rel(p, d, 1), d)) return 1;
  if (isSidePowered(s, p, D_DOWN)) return 1;
  Pos u = rel(p, D_UP, 1);
  for (int d = 0; d < 6; d++) if (d != D_DOWN && isSidePowered(s, rel(u, d, 1), d)) return 1;
  return 0;
}
/* @ref Java: [BlockPistonBase:409-466] (no Lean model: linked directly) */
static int canPush(St *s, BS st, Pos p, int facing, int destroy, int p5) {   /* [BlockPistonBase:409-466] */
  int t = TY(st);
  if (t == T_OBSID) return 0;
  int y = worldY(s, p);                                              /* world border: never reached */
  if (!(y >= 0 && (facing != D_DOWN || y != 0))) return 0;
  if (!(y <= 255 && (facing != D_UP || y != 255))) return 0;
  if (!isPistonT(t)) {
    if (t == T_MOVING) return 0;                                     /* hardness -1 */
    switch (pushReaction(st)) {
      case PR_BLOCK: return 0;
      case PR_DESTROY: return destroy;
      case PR_PUSH_ONLY: return facing == p5;
      default: break;
    }
  } else if (B1(st)) return 0;
  return !hasTileEntity(t);
}
typedef struct { Pos mv[MAXL + 1]; int nm; Pos ds[MAXL + 1]; int nd; Pos pistonPos, toMove; int dir; } Res;   /* BlockPistonStructureHelper */
/* @ref Java: [BlockPistonStructureHelper:101-104] (no Lean model: linked directly) */
static int resIdx(Res *r, Pos q) { for (int i = 0; i < r->nm; i++) if (r->mv[i] == q) return i; return -1; }
static int addBlockLine(St *s, Res *r, Pos origin, int fdir);
/* @ref Java: [BlockPistonStructureHelper:211-222] (no Lean model: linked directly) */
static int addBranching(St *s, Res *r, Pos from) {   /* [BlockPistonStructureHelper:211-222] */
  for (int d = 0; d < 6; d++) if (AXIS[d] != AXIS[r->dir] && !addBlockLine(s, r, rel(from, d, 1), d)) return 0;
  return 1;
}
/* @ref Java: [BlockPistonStructureHelper:197-209] (no Lean model: linked directly) */
static void reorder(Res *r, int a, int b) {   /* reorderListAtCollision(a, b) [197-209] */
  Pos t[MAXL + 1]; int n = 0;
  for (int i = 0; i < b; i++) t[n++] = r->mv[i];
  for (int i = r->nm - a; i < r->nm; i++) t[n++] = r->mv[i];
  for (int i = b; i < r->nm - a; i++) t[n++] = r->mv[i];
  memcpy(r->mv, t, sizeof(Pos) * (size_t)n);
}
/* @ref Java: [BlockPistonStructureHelper:84-195] (no Lean model: linked directly) */
static int addBlockLine(St *s, Res *r, Pos origin, int fdir) {   /* [BlockPistonStructureHelper:84-195], push limit 12 */
  BS st = get(s, origin);
  if (st == AIR) return 1;
  if (!canPush(s, st, origin, r->dir, 0, fdir)) return 1;
  if (origin == r->pistonPos) return 1;
  if (resIdx(r, origin) >= 0) return 1;
  int i = 1;
  if (i + r->nm > 12) return 0;
  int back = opp(r->dir);
  while (TY(st) == T_SLIME) {
    Pos q = rel(origin, back, i); st = get(s, q);
    if (st == AIR || !canPush(s, st, q, r->dir, 0, back) || q == r->pistonPos) break;
    ++i;
    if (i + r->nm > 12) return 0;
  }
  int i1 = 0;
  for (int j = i - 1; j >= 0; --j) { r->mv[r->nm++] = rel(origin, back, j); ++i1; }
  for (int j1 = 1;; ++j1) {
    Pos q = rel(origin, r->dir, j1);
    int k = resIdx(r, q);
    if (k > -1) {
      reorder(r, i1, k);
      for (int l = 0; l <= k + i1; ++l) { Pos q2 = r->mv[l]; if (TY(get(s, q2)) == T_SLIME && !addBranching(s, r, q2)) return 0; }
      return 1;
    }
    st = get(s, q);
    if (st == AIR) return 1;
    if (!canPush(s, st, q, r->dir, 1, r->dir) || q == r->pistonPos) return 0;
    if (pushReaction(st) == PR_DESTROY) { r->ds[r->nd++] = q; return 1; }
    if (r->nm >= 12) return 0;
    r->mv[r->nm++] = q; ++i1;
  }
}
/* @ref Java: [BlockPistonStructureHelper:29-82] (no Lean model: linked directly) */
static int canMove(St *s, Res *r, Pos pistonPos, int facing, int extending) {   /* [BlockPistonStructureHelper:29-82] */
  r->pistonPos = pistonPos; r->nm = r->nd = 0;
  if (extending) { r->dir = facing; r->toMove = rel(pistonPos, facing, 1); }
  else { r->dir = opp(facing); r->toMove = rel(pistonPos, facing, 2); }
  BS st = get(s, r->toMove);
  if (!canPush(s, st, r->toMove, r->dir, 0, r->dir)) {
    if (pushReaction(st) == PR_DESTROY) { r->ds[r->nd++] = r->toMove; return 1; }
    return 0;
  }
  if (!addBlockLine(s, r, r->toMove, r->dir)) return 0;
  for (int i = 0; i < r->nm; i++) { Pos q = r->mv[i]; if (TY(get(s, q)) == T_SLIME && !addBranching(s, r, q)) return 0; }
  return 1;
}
static BS actualState(St *s, Pos p, BS st);
/* @ref Java: [BlockPistonBase:177-238] (no Lean model: linked directly) */
static void checkForMove(St *s, Pos p, BS st) {   /* [BlockPistonBase:177-238] */
  int f = FA(st), want = shouldBeExtended(s, p, f), ext = B1(st);
  if (want && !ext) { Res r; if (canMove(s, &r, p, f, 1)) addBlockEvent(s, p, TY(st), 0, f); }
  else if (!want && ext) addBlockEvent(s, p, TY(st), 1, f);
}
/* @ref Java: [BlockPistonBase:476-598] (no Lean model: linked directly) */
static int doMove(St *s, Pos p, int dir, int extending, int sticky) {   /* [BlockPistonBase:476-598] */
  if (!extending) setBlockToAir(s, rel(p, dir, 1));
  Res r;
  if (!canMove(s, &r, p, dir, extending)) return 0;
  BS l1[MAXL + 1];
  for (int i = 0; i < r.nm; i++) l1[i] = actualState(s, r.mv[i], get(s, r.mv[i]));
  int k = r.nm + r.nd; BS ab[2 * MAXL + 2];
  int mdir = extending ? dir : opp(dir);
  for (int j = r.nd - 1; j >= 0; --j) {                               /* destroy loop: drops ignored (doTileDrops false) */
    Pos q = r.ds[j]; BS st = get(s, q);
    setBlockState(s, q, AIR, 4);
    ab[--k] = st;
  }
  for (int l = r.nm - 1; l >= 0; --l) {
    Pos q = r.mv[l]; BS st = get(s, q);
    setBlockState(s, q, AIR, 2);
    q = rel(q, mdir, 1);
    setBlockState(s, q, MOVINGB(0, dir), 4);                          /* PISTON_EXTENSION default TYPE (normal), FACING dir */
    setTileEntity(s, q, newPistonTE(s, l1[l], dir, extending, 0));
    ab[--k] = st;
  }
  Pos hp = rel(p, dir, 1);
  if (extending) {
    setBlockState(s, hp, MOVINGB(sticky, dir), 4);
    setTileEntity(s, hp, newPistonTE(s, HEADB(sticky, dir, 0), dir, 1, 1));
  }
  for (int i1 = r.nd - 1; i1 >= 0; --i1) notifyNeighbors(s, r.ds[i1], TY(ab[k++]), 0);
  for (int j1 = r.nm - 1; j1 >= 0; --j1) notifyNeighbors(s, r.mv[j1], TY(ab[k++]), 0);
  if (extending) notifyNeighbors(s, hp, T_HEAD, 0);
  return 1;
}
static void clearPistonTE(St *s, int id);
/* @ref Java: [BlockPistonBase:306-389] (no Lean model: linked directly) */
static int pistonEvent(St *s, Pos p, BS st, int id, int param) {   /* BlockPistonBase.eventReceived [306-389] */
  int f = FA(st), sticky = TY(st) == T_STICKY;
  int want = shouldBeExtended(s, p, f);
  if (want && id == 1) { setBlockState(s, p, setB1(st, 1), 2); return 0; }
  if (!want && id == 0) return 0;
  if (id == 0) {
    if (!doMove(s, p, f, 1, sticky)) return 0;
    setBlockState(s, p, setB1(st, 1), 3);
  } else if (id == 1) {
    int t1 = getTileEntity(s, rel(p, f, 1));
    if (t1 >= 0 && s->tes[t1].kind == TE_PISTON) clearPistonTE(s, t1);
    setBlockState(s, p, MOVINGB(sticky, f), 3);
    setTileEntity(s, p, newPistonTE(s, PISTONB(sticky, param & 7, 0), f, 0, 1));   /* getStateFromMeta(param) */
    if (sticky) {
      Pos q = rel(p, f, 2); BS qs = get(s, q); int flag1 = 0;
      if (TY(qs) == T_MOVING) {
        int t = getTileEntity(s, q);
        if (t >= 0 && s->tes[t].kind == TE_PISTON && s->tes[t].facing == f && s->tes[t].extending) { clearPistonTE(s, t); flag1 = 1; }
      }
      if (!flag1 && qs != AIR && canPush(s, qs, q, opp(f), 0, f) && (pushReaction(qs) == PR_NORMAL || isPistonT(TY(qs))))
        doMove(s, p, f, 0, sticky);
    } else setBlockToAir(s, rel(p, f, 1));
  }
  return 1;
}
/* @ref Java: [TileEntityPiston:408-441] (no Lean model: linked directly) */
static void clearPistonTE(St *s, int id) {   /* TileEntityPiston.clearPistonTileEntity [408-441] */
  TE *t = &s->tes[id];
  if (t->lastProgress < 1.0f && t->hasWorld) {
    t->progress = 1.0f; t->lastProgress = t->progress;
    Pos p = t->pos;
    removeTileEntity(s, p);
    s->tes[id].invalid = 1;
    if (TY(get(s, p)) == T_MOVING) { BS ps = s->tes[id].state; setBlockState(s, p, ps, 3); neighborChanged(s, p, TY(ps), p); }
  }
}
/* @ref Java: [TileEntityPiston:446-498] (no Lean model: linked directly) */
static void pistonTEUpdate(St *s, int id) {   /* TileEntityPiston.update [446-498] */
  TE *t = &s->tes[id];
  t->lastTicked = s->totalTime;
  t->lastProgress = t->progress;
  if (t->lastProgress >= 1.0f) {
    Pos p = t->pos;
    removeTileEntity(s, p);
    s->tes[id].invalid = 1;
    if (TY(get(s, p)) == T_MOVING) { BS ps = s->tes[id].state; setBlockState(s, p, ps, 3); neighborChanged(s, p, TY(ps), p); }
  } else {
    float f = t->progress + 0.5f;
    pistonMoveEntities(s, id, f);
    t = &s->tes[id];
    t->progress = f;
    if (t->progress >= 1.0f) t->progress = 1.0f;
  }
}

/* ------------------------------------------------------------------ observer [BlockObserver:61-175] */
/* @ref Java: [BlockObserver:115-121] (no Lean model: linked directly) */
static void observerFront(St *s, Pos p, BS st) {   /* updateNeighborsInFront */
  int f = FA(st); Pos b = rel(p, opp(f), 1);
  neighborChanged(s, b, T_OBS, p);
  notifyNeighborsExcept(s, b, T_OBS, f);
}
/* @ref Java: [BlockObserver:93-113] (no Lean model: linked directly) */
static void observerStart(St *s, Pos p, BS st) {   /* startSignal (observerPoweredTerracotta default false) */
  if (!B1(st) && !isUpdateScheduled(s, p, T_OBS)) scheduleUpdate(s, p, T_OBS, 2);
}
/* @ref Java: [BlockObserver:61-74] (no Lean model: linked directly) */
static void observerTick(St *s, Pos p, BS st) {
  if (B1(st)) setBlockState(s, p, setB1(st, 0), 2);
  else { setBlockState(s, p, setB1(st, 1), 2); scheduleUpdate(s, p, T_OBS, 2); }
  observerFront(s, p, st);
}
/* @ref Java: [World:724-770] (no Lean model: linked directly) */
static void observedNeighborChanged(St *s, Pos p, int blk, Pos from) {   /* [World:724-770] -> BlockObserver [85-91] */
  (void)blk;
  BS st = get(s, p);
  if (TY(st) != T_OBS) return;
  enter(s);
  if (rel(p, FA(st), 1) == from) observerStart(s, p, st);
  leave(s);
}

/* ------------------------------------------------------------------ dispatch */
/* @ref Java: [BlockWall:136-148] (no Lean model: linked directly) */
static int wallConnects(St *s, Pos q, int face) {   /* BlockWall.canConnectTo [BlockWall:136-148] */
  BS b = get(s, q); int t = TY(b), fs = faceShape(b, face);
  int except = t == T_LEAVES || t == T_TRAP || t == T_GLASS || isPistonT(t) || t == T_HEAD;   /* isExceptBlockForAttachWithPiston [Block:351-359] */
  int flag = fs == FS_MPOLE_THICK || (fs == FS_MPOLE && t == T_GATE);
  return (!except && fs == FS_SOLID) || flag;
}
/* @ref Java: [BlockWall:190-198] (no Lean model: linked directly) */
static BS actualState(St *s, Pos p, BS st) {   /* getActualState */
  if (TY(st) == T_WALL) {                      /* [BlockWall:190-198] */
    int n = wallConnects(s, rel(p, D_NORTH, 1), D_SOUTH), e = wallConnects(s, rel(p, D_EAST, 1), D_WEST);
    int so = wallConnects(s, rel(p, D_SOUTH, 1), D_NORTH), w = wallConnects(s, rel(p, D_WEST, 1), D_EAST);
    int f4 = (n && !e && so && !w) || (!n && e && !so && w);
    return WALLB(!f4 || get(s, rel(p, D_UP, 1)) != AIR, n, e, so, w);
  }
  if (TY(st) == T_GATE) {                      /* [BlockFenceGate:70-80] */
    int ax = AXIS[FA(st)];
    if ((ax == 2 && (TY(get(s, rel(p, D_WEST, 1))) == T_WALL || TY(get(s, rel(p, D_EAST, 1))) == T_WALL)) ||
        (ax == 0 && (TY(get(s, rel(p, D_NORTH, 1))) == T_WALL || TY(get(s, rel(p, D_SOUTH, 1))) == T_WALL)))
      return st | (1u << 10);
  }
  return st;
}
/* ------------------------------------------------------------------ rails [BlockRailBase:101-695, BlockRail, BlockRailPowered, BlockRailDetector] */
typedef struct { Pos pos; BS st; int straight; int n; Pos c[6]; } Rail;   /* BlockRailBase.Rail; straight = BlockRailBase.isPowered */
/* @ref Java: [BlockRailBase:294-340] (no Lean model: linked directly) */
static void railConns(Rail *r, int sh) {   /* updateConnectedRails [294-340] */
  Pos p = r->pos; r->n = 0;
#define RC(q) (r->c[r->n++] = (q))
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
/* @ref Java: [BlockRailBase:278-287] (no Lean model: linked directly) */
static void railInit(Rail *r, Pos p, BS st) { r->pos = p; r->st = st; r->straight = TY(st) != T_RAIL; railConns(r, XV(st)); }
/* @ref Java: [BlockRailBase:365-389] (no Lean model: linked directly) */
static int findRailAt(St *s, Pos q, Rail *o) {   /* [365-389] */
  BS b = get(s, q); if (isRailT(TY(b))) { railInit(o, q, b); return 1; }
  Pos u = rel(q, D_UP, 1); b = get(s, u); if (isRailT(TY(b))) { railInit(o, u, b); return 1; }
  Pos d = rel(q, D_DOWN, 1); b = get(s, d); if (isRailT(TY(b))) { railInit(o, d, b); return 1; }
  return 0;
}
/* @ref C-only [H]: same x and z of two grid indices */
static inline int sameXZ(Pos a, Pos b) { return (a - b) % (BX * BZ) == 0; }
/* @ref Java: [BlockRailBase:391-409] (no Lean model: linked directly) */
static int railConnectedTo(const Rail *r, Pos q) { for (int i = 0; i < r->n; i++) if (sameXZ(r->c[i], q)) return 1; return 0; }
/* @ref Java: [BlockRailBase:342-357] (no Lean model: linked directly) */
static void railRemoveSoft(St *s, Rail *r) {   /* [342-357] */
  for (int i = 0; i < r->n; i++) {
    Rail f;
    if (findRailAt(s, r->c[i], &f) && railConnectedTo(&f, r->pos)) r->c[i] = f.pos;
    else { memmove(r->c + i, r->c + i + 1, sizeof(Pos) * (size_t)(r->n - i - 1)); r->n--; i--; }
  }
}
/* @ref C-only [H]: BlockRailBase.isRailBlock(world, pos) */
static inline int isRailAt(St *s, Pos q) { return isRailT(TY(get(s, q))); }
/* @ref Java: [BlockRailBase:359-362] (no Lean model: linked directly) */
static int railHasRailAt(St *s, Pos q) { return isRailAt(s, q) || isRailAt(s, rel(q, D_UP, 1)) || isRailAt(s, rel(q, D_DOWN, 1)); }
/* @ref Java: [BlockRailBase:414-427] (no Lean model: linked directly) */
static int railCountAdjacent(St *s, const Rail *r) {
  int i = 0; for (int d = D_NORTH; d <= D_EAST; d++) if (railHasRailAt(s, rel(r->pos, d, 1))) i++;
  return i;
}
/* @ref Java: [BlockRailBase:429-432] (no Lean model: linked directly) */
static int railCanConnectTo(const Rail *r, const Rail *o) { return railConnectedTo(r, o->pos) || r->n != 2; }
/* @ref Java: [BlockRailBase:434-513] (no Lean model: linked directly) */
static void railConnectTo(St *s, Rail *r, const Rail *o) {   /* [434-513] */
  if (r->n < 6) r->c[r->n++] = o->pos;
  Pos p = r->pos;
  int f = railConnectedTo(r, rel(p, D_NORTH, 1)), f1 = railConnectedTo(r, rel(p, D_SOUTH, 1));
  int f2 = railConnectedTo(r, rel(p, D_WEST, 1)), f3 = railConnectedTo(r, rel(p, D_EAST, 1));
  int dir = -1;
  if (f || f1) dir = RS_NS;
  if (f2 || f3) dir = RS_EW;
  if (!r->straight) {
    if (f1 && f3 && !f && !f2) dir = RS_SE;
    if (f1 && f2 && !f && !f3) dir = RS_SW;
    if (f && f2 && !f1 && !f3) dir = RS_NW;
    if (f && f3 && !f1 && !f2) dir = RS_NE;
  }
  if (dir == RS_NS) { if (isRailAt(s, rel(rel(p, D_NORTH, 1), D_UP, 1))) dir = RS_AN; if (isRailAt(s, rel(rel(p, D_SOUTH, 1), D_UP, 1))) dir = RS_AS; }
  if (dir == RS_EW) { if (isRailAt(s, rel(rel(p, D_EAST, 1), D_UP, 1))) dir = RS_AE; if (isRailAt(s, rel(rel(p, D_WEST, 1), D_UP, 1))) dir = RS_AW; }
  if (dir < 0) dir = RS_NS;
  r->st = withShape(r->st, dir);
  setBlockState(s, r->pos, r->st, 3);
}
/* @ref Java: [BlockRailBase:515-528] (no Lean model: linked directly) */
static int railHasNeighborRail(St *s, const Rail *r, Pos q) {   /* [515-528] */
  Rail f; if (!findRailAt(s, q, &f)) return 0;
  railRemoveSoft(s, &f);
  return railCanConnectTo(&f, r);
}
/* @ref Java: [BlockRailBase:530-691] (no Lean model: linked directly) */
static BS railPlace(St *s, Rail *r, int powered, int initial) {   /* place [530-691] */
  Pos p = r->pos;
  Pos pn = rel(p, D_NORTH, 1), ps = rel(p, D_SOUTH, 1), pw = rel(p, D_WEST, 1), pe = rel(p, D_EAST, 1);
  int f = railHasNeighborRail(s, r, pn), f1 = railHasNeighborRail(s, r, ps), f2 = railHasNeighborRail(s, r, pw), f3 = railHasNeighborRail(s, r, pe);
  int dir = -1;
  if ((f || f1) && !f2 && !f3) dir = RS_NS;
  if ((f2 || f3) && !f && !f1) dir = RS_EW;
  if (!r->straight) {
    if (f1 && f3 && !f && !f2) dir = RS_SE;
    if (f1 && f2 && !f && !f3) dir = RS_SW;
    if (f && f2 && !f1 && !f3) dir = RS_NW;
    if (f && f3 && !f1 && !f2) dir = RS_NE;
  }
  if (dir < 0) {
    if (f || f1) dir = RS_NS;
    if (f2 || f3) dir = RS_EW;
    if (!r->straight) {
      if (powered) {
        if (f1 && f3) dir = RS_SE;
        if (f2 && f1) dir = RS_SW;
        if (f3 && f) dir = RS_NE;
        if (f && f2) dir = RS_NW;
      } else {
        if (f && f2) dir = RS_NW;
        if (f3 && f) dir = RS_NE;
        if (f2 && f1) dir = RS_SW;
        if (f1 && f3) dir = RS_SE;
      }
    }
  }
  if (dir == RS_NS) { if (isRailAt(s, rel(pn, D_UP, 1))) dir = RS_AN; if (isRailAt(s, rel(ps, D_UP, 1))) dir = RS_AS; }
  if (dir == RS_EW) { if (isRailAt(s, rel(pe, D_UP, 1))) dir = RS_AE; if (isRailAt(s, rel(pw, D_UP, 1))) dir = RS_AW; }
  if (dir < 0) dir = RS_NS;
  railConns(r, dir);
  r->st = withShape(r->st, dir);
  if (initial || get(s, p) != r->st) {
    setBlockState(s, p, r->st, 3);
    for (int i = 0; i < r->n; i++) {
      Rail o;
      if (findRailAt(s, r->c[i], &o)) { railRemoveSoft(s, &o); if (railCanConnectTo(&o, r)) railConnectTo(s, &o, r); }
    }
  }
  return r->st;
}
/* @ref Java: [BlockRailBase:173-176] (no Lean model: linked directly) */
static BS railUpdateDir(St *s, Pos p, BS st, int initial) { Rail r; railInit(&r, p, st); return railPlace(s, &r, isBlockPowered(s, p), initial); }
static int poweredSame(St *s, Pos q, int fwd, int dist, int dir, int t);
/* @ref Java: [BlockRailPowered:37-151] (no Lean model: linked directly) */
static int poweredFind(St *s, Pos p, BS st, int fwd, int dist) {   /* findPoweredRailSignal [BlockRailPowered:37-151], railPowerLimit 9 */
  if (dist >= 8) return 0;
  P3 c = toP3(s, p); int i = c.x, j = c.y, k = c.z, flag = 1, dir = XV(st);
  switch (dir) {
    case RS_NS: if (fwd) ++k; else --k; break;
    case RS_EW: if (fwd) --i; else ++i; break;
    case RS_AE: if (fwd) --i; else { ++i; ++j; flag = 0; } dir = RS_EW; break;
    case RS_AW: if (fwd) { --i; ++j; flag = 0; } else ++i; dir = RS_EW; break;
    case RS_AN: if (fwd) ++k; else { --k; ++j; flag = 0; } dir = RS_NS; break;
    case RS_AS: if (fwd) { ++k; ++j; flag = 0; } else --k; dir = RS_NS; break;
  }
  P3 q = {i, j, k}; Pos qi = toIx(s, q);
  if (poweredSame(s, qi, fwd, dist, dir, TY(st))) return 1;
  return flag && poweredSame(s, rel(qi, D_DOWN, 1), fwd, dist, dir, TY(st));
}
/* @ref Java: [BlockRailPowered:153-188] (no Lean model: linked directly) */
static int poweredSame(St *s, Pos q, int fwd, int dist, int dir, int t) {   /* isSameRailWithPower [153-188] */
  BS b = get(s, q); if (TY(b) != t) return 0;
  int sh = XV(b);
  if (dir == RS_EW && (sh == RS_NS || sh == RS_AN || sh == RS_AS)) return 0;
  if (dir == RS_NS && (sh == RS_EW || sh == RS_AE || sh == RS_AW)) return 0;
  if (!B1(b)) return 0;
  return isBlockPowered(s, q) ? 1 : poweredFind(s, q, b, fwd, dist + 1);
}
static void stateNeighborChanged(St *s, BS st, Pos p, int blk, Pos from);
/* @ref Java: [BlockRail:22-28] (no Lean model: linked directly) */
static void railUpdateState(St *s, BS st, Pos p, int blk) {
  int t = TY(st);
  if (t == T_RAIL) {                                                   /* [BlockRail:22-28] */
    Rail r; railInit(&r, p, st);
    if (canProvidePowerT(blk) && railCountAdjacent(s, &r) == 3) railUpdateDir(s, p, st, 0);
  } else if (t == T_PRAIL || t == T_ARAIL) {                           /* [BlockRailPowered:190-206] */
    int flag = B1(st);
    int flag1 = isBlockPowered(s, p) || poweredFind(s, p, st, 1, 0) || poweredFind(s, p, st, 0, 0);
    if (flag1 != flag) {
      setBlockState(s, p, setB1(st, flag1), 3);
      notifyNeighbors(s, rel(p, D_DOWN, 1), t, 0);
      if (isAscending(XV(st))) notifyNeighbors(s, rel(p, D_UP, 1), t, 0);
    }
  }
}
static int detectorHasCart(St *s, Pos p);
/* @ref Java: [BlockRailDetector:118-153] (no Lean model: linked directly) */
static void detectorUpdate(St *s, Pos p, BS st) {   /* updatePoweredState [BlockRailDetector:118-153] */
  int flag = B1(st), flag1 = detectorHasCart(s, p);
  if (flag1 != flag) {
    setBlockState(s, p, setB1(st, flag1), 3);
    Rail r; railInit(&r, p, st);                                       /* updateConnectedRails with the OLD state [155-168] */
    for (int i = 0; i < r.n; i++) { BS b = get(s, r.c[i]); stateNeighborChanged(s, b, r.c[i], TY(b), p); }
    notifyNeighbors(s, p, T_DRAIL, 0);
    notifyNeighbors(s, rel(p, D_DOWN, 1), T_DRAIL, 0);
  }
  if (flag1) scheduleUpdate(s, p, T_DRAIL, 20);
}
/* @ref Java: [World:679-722] (no Lean model: linked directly) */
static void neighborChanged(St *s, Pos p, int blk, Pos from) { stateNeighborChanged(s, get(s, p), p, blk, from); }   /* World.neighborChanged [679-722] */
/* @ref Java: [World:686-693] (no Lean model: linked directly) */
static void stateNeighborChanged(St *s, BS st, Pos p, int blk, Pos from) {   /* IBlockState.neighborChanged */
  enter(s);
  switch (TY(st)) {
    case T_PISTON: case T_STICKY: checkForMove(s, p, st); break;
    case T_HEAD: {                                                   /* [BlockPistonExtension:201-215] */
      Pos b = rel(p, opp(FA(st)), 1); BS bs = get(s, b);
      if (!isPistonT(TY(bs))) setBlockToAir(s, p);
      else checkForMove(s, b, bs);
      break; }
    case T_MOVING: (void)getTileEntity(s, p); break;                 /* [BlockPistonMoving:178-184] */
    case T_NOTE: {                                                   /* [BlockNote:43-79] (noteBlockImitationOf1_13 false) */
      int pw = isBlockPowered(s, p); int t = getTileEntity(s, p);
      if (t >= 0 && s->tes[t].kind == TE_NOTE && s->tes[t].prevPowered != pw) {
        if (pw && get(s, rel(p, D_UP, 1)) == AIR) addBlockEvent(s, p, T_NOTE, noteIdOf(get(s, rel(p, D_DOWN, 1))), s->tes[t].note);   /* triggerNote (sound only) */
        s->tes[t].prevPowered = (uint8_t)pw;
      }
      break; }
    case T_LAMP: if (isBlockPowered(s, p)) setBlockState(s, p, (BS)T_LITLAMP, 2); break;       /* [BlockRedstoneLight:52-65] */
    case T_LITLAMP: if (!isBlockPowered(s, p)) scheduleUpdate(s, p, T_LITLAMP, 4); break;
    case T_TRAP: {                                                   /* [BlockTrapDoor:146-166] */
      int pw = isBlockPowered(s, p);
      if (pw || canProvidePowerT(blk)) { if (B1(st) != pw) setBlockState(s, p, setB1(st, pw), 2); }
      break; }
    case T_GATE: {                                                   /* [BlockFenceGate:195-213] */
      int pw = isBlockPowered(s, p);
      if (B1(st) != pw) setBlockState(s, p, (st & ~(3u << 8)) | (BS)pw << 8 | (BS)pw << 9, 2);
      break; }
    case T_SAND: case T_ANVIL: scheduleUpdate(s, p, TY(st), 2); break;   /* [BlockFalling:43-46] */
    case T_TNT: if (isBlockPowered(s, p)) { tntPrimeAt(s, p); setBlockToAir(s, p); } break;   /* [BlockTNT:58-67] */
    case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL: {         /* [BlockRailBase:127-167] */
      int sh = XV(st), flag = !isTopSolid(get(s, rel(p, D_DOWN, 1)));
      if (sh == RS_AE && !isTopSolid(get(s, rel(p, D_EAST, 1)))) flag = 1;
      else if (sh == RS_AW && !isTopSolid(get(s, rel(p, D_WEST, 1)))) flag = 1;
      else if (sh == RS_AN && !isTopSolid(get(s, rel(p, D_NORTH, 1)))) flag = 1;
      else if (sh == RS_AS && !isTopSolid(get(s, rel(p, D_SOUTH, 1)))) flag = 1;
      if (flag && get(s, p) != AIR) setBlockToAir(s, p);
      else railUpdateState(s, st, p, blk);
      break; }
    default: break;
  }
  leave(s);
  (void)from;
}
/* @ref Java: [Chunk:617-627] (no Lean model: linked directly) */
static void breakBlock(St *s, Pos p, BS old) {
  enter(s);
  switch (TY(old)) {
    case T_MOVING: {                                                 /* [BlockPistonMoving:60-72] */
      int t = getTileEntity(s, p);
      if (t >= 0 && s->tes[t].kind == TE_PISTON) clearPistonTE(s, t); else removeTileEntity(s, p);
      break; }
    case T_NOTE: removeTileEntity(s, p); break;                      /* BlockContainer.breakBlock [62-66] */
    case T_HEAD: {                                                   /* [BlockPistonExtension:141-153] */
      Pos b = rel(p, opp(FA(old)), 1); BS bs = get(s, b);
      if (isPistonT(TY(bs)) && B1(bs)) setBlockToAir(s, b);
      break; }
    case T_OBS: if (B1(old) && isUpdateScheduled(s, p, T_OBS)) observerFront(s, p, setB1(old, 0)); break;   /* [BlockObserver:169-175] */
    case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL:          /* [BlockRailBase:189-203] */
      if (isAscending(XV(old))) notifyNeighbors(s, rel(p, D_UP, 1), TY(old), 0);
      if (TY(old) != T_RAIL) { notifyNeighbors(s, p, TY(old), 0); notifyNeighbors(s, rel(p, D_DOWN, 1), TY(old), 0); }
      break;
    case T_LEAVES:                                                   /* [BlockLeaves:34-61] */
      for (int a = -1; a <= 1; a++) for (int b = -1; b <= 1; b++) for (int c = -1; c <= 1; c++) {
        Pos q = p + a * OFF[D_EAST] + b * OFF[D_UP] + c * OFF[D_SOUTH]; BS qs = get(s, q);
        if (TY(qs) == T_LEAVES && !B1(qs)) setBlockState(s, q, setB1(qs, 1), 4);
      }
      break;
    default: break;
  }
  leave(s);
}
/* @ref Java: [Chunk:675-678] (no Lean model: linked directly) */
static void onBlockAdded(St *s, Pos p, BS st) {
  enter(s);
  switch (TY(st)) {
    case T_PISTON: case T_STICKY: if (getTileEntity(s, p) < 0) checkForMove(s, p, st); break;   /* [BlockPistonBase:160-166] */
    case T_OBS: if (B1(st)) observerTick(s, p, st); observerStart(s, p, st); break;               /* [BlockObserver:153-164] */
    case T_LAMP: if (isBlockPowered(s, p)) setBlockState(s, p, (BS)T_LITLAMP, 2); break;          /* [BlockRedstoneLight:32-46] */
    case T_LITLAMP: if (!isBlockPowered(s, p)) setBlockState(s, p, (BS)T_LAMP, 2); break;
    case T_SAND: case T_ANVIL: scheduleUpdate(s, p, TY(st), 2); break;                             /* [BlockFalling:33-36] */
    case T_TNT: if (isBlockPowered(s, p)) { tntPrimeAt(s, p); setBlockToAir(s, p); } break;      /* [BlockTNT:41-52] */
    case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL: {                                     /* [BlockRailBase:109-121] */
      BS st2 = railUpdateDir(s, p, st, 1);
      if (TY(st) != T_RAIL) stateNeighborChanged(s, st2, p, TY(st), p);
      if (TY(st) == T_DRAIL) detectorUpdate(s, p, st);                                          /* [BlockRailDetector:173-177] */
      break; }
    default: break;
  }
  leave(s);
}
/* @ref Java: [WorldServer:955-963] (no Lean model: linked directly) */
static void blockTickDispatch(St *s, Pos p, BS st) {   /* Block.updateTick */
  enter(s);
  switch (TY(st)) {
    case T_OBS: observerTick(s, p, st); break;
    case T_LITLAMP: if (!isBlockPowered(s, p)) setBlockState(s, p, (BS)T_LAMP, 2); break;          /* [BlockRedstoneLight:67-79] */
    case T_SAND: case T_ANVIL:                                                                     /* checkFallable [BlockFalling:56-88] */
      if (get(s, rel(p, D_DOWN, 1)) == AIR && worldY(s, p) >= 0) fallingBlockSpawn(s, p, st);
      break;
    case T_DRAIL: if (B1(st)) detectorUpdate(s, p, st); break;                                    /* [BlockRailDetector:85-91] */
    default: break;
  }
  leave(s);
}
/* @ref Java: [WorldServer:1507-1516] (no Lean model: linked directly) */
static int eventReceived(St *s, Pos p, BS st, int id, int param) {
  int r = 0;
  enter(s);
  switch (TY(st)) {
    case T_PISTON: case T_STICKY: r = pistonEvent(s, p, st, id, param); break;
    case T_NOTE: r = 1; break;                                       /* sound + particle only [BlockNote:147-153] */
    default: break;
  }
  leave(s);
  return r;
}

#include "ument.h"

/* ------------------------------------------------------------------ tile-entity phase [World:1802-1904] */
/* @ref Java: [World:1802-1904] (no Lean model: linked directly) */
static void tileEntityPhase(St *s) {
  s->processing = 1;
  for (int i = 0; i < s->ntickable; ) {
    int id = s->tickable[i]; TE *t = &s->tes[id];
    if (!t->invalid && t->hasWorld && validPos(s, t->pos)) pistonTEUpdate(s, id);
    t = &s->tes[id];
    if (t->invalid) {
      memmove(s->tickable + i, s->tickable + i + 1, (size_t)(s->ntickable - i - 1) * sizeof *s->tickable); s->ntickable--;
      listRemove(s->loaded, &s->nloaded, id);
      if (validPos(s, t->pos)) chunkRemoveTE(s, t->pos);
    } else i++;
  }
  s->processing = 0;
  for (int j = 0; j < s->nadded; j++) {
    int id = s->added[j];
    if (!s->tes[id].invalid) {
      if (!listHas(s->loaded, s->nloaded, id)) worldAddTE(s, id);
      if (validPos(s, s->tes[id].pos)) chunkAddTE(s, s->tes[id].pos, id);
    }
  }
  s->nadded = 0;
}

/* ------------------------------------------------------------------ server tick [WorldServer:212-374; MinecraftServer:870-890] */
/* @ref Java: [WorldServer:284-356] (no Lean model: linked directly) */
static void serverTick(St *s) {
  s->depth = 0;
  s->totalTime++;
  tickUpdates(s);
  sendQueuedBlockEvents(s);
  entityPhase(s);
  tileEntityPhase(s);
}

/* @ref C-only [H]: clears the world for a new run */
static void resetSt(St *s, int32_t ox, int32_t oy, int32_t oz) {
  for (int i = 0; i < s->ntl; i++) { s->cell[s->tlist[i]].bs = AIR; s->cell[s->tlist[i]].te = -1; s->touched[s->tlist[i]] = 0; }
  static int first = 1;
  if (first) { for (long i = 0; i < NCELL; i++) { s->cell[i].bs = AIR; s->cell[i].te = -1; } first = 0; }
  s->ntl = 0; s->ox = ox; s->oy = oy; s->oz = oz;
  s->totalTime = 0; s->npend = s->nthis = 0; s->tickIds = 0; s->nev[0] = s->nev[1] = 0; s->evCur = 0;
  s->ntes = s->nloaded = s->ntickable = s->nadded = 0; s->processing = 0; s->depth = 0;
  entReset(s);
}
#endif
