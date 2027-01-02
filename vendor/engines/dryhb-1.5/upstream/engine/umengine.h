/* umengine.h: MC 1.5 block engine (MC1.5/Core_tnt). Ported from MC1.8/Core_tnt, then changed to follow the 1.5 server code
   (ai/Other_MC_version/src_1_5/net/minecraft/src, MCP names where known, decompiled). 1.5 has: block id + 4-bit metadata
   (setBlockAndMetadataWithNotify runs breakBlock/onBlockAdded on any id or meta change, setBlockMetadataWithNotify on none),
   recursive depth-first neighbour updates, NextTickListEntry ticks (cap 1000 per tick), double-buffered block events, one
   World.loadedTileEntityList, and the pre-1.7 piston code (canExtend / tryExtend, no structure helper, no slime).
   Checked against the real 1.5 server code by oracle/WSim.java (tests/wsim_check.py).

   Box: the world is a fixed grid of BX x BY x BZ cells (x fastest, then z, then y) at origin (ox, oy, oz); writes must keep
   MG cells to the box faces (else 254). Positions outside the build height y in read as air, as in World. */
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
/* notifyNeighborsOfStateChange order W E D U N S [World] */
static const uint8_t NB_ORDER[6] = {D_WEST, D_EAST, D_DOWN, D_UP, D_NORTH, D_SOUTH};
/* getStrongPower(pos) order D U N S W E [World] */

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
enum { T_AIR, T_SANDSTONE, T_GLASS, T_RSB, T_NOTE, T_LAMP, T_LITLAMP, T_PISTON, T_STICKY, T_HEAD, T_MOVING, T_OBSID,
       T_SAND, T_ANVIL, T_SLAB, T_DSLAB, T_GATE, T_WALL, T_RAIL, T_PRAIL, T_ARAIL, T_DRAIL, T_TNT, T_LEAVES, T_LEVER, NTYPES };
/* 1.5 block ids (Block.blocksList) */
static const int BID[NTYPES] = {0, 24, 20, 152, 25, 123, 124, 33, 29, 34, 36, 49, 12, 145, 126, 125, 107, 139, 66, 27, 157, 28, 46, 18, 69};
/* BS = packed (block, metadata): type 5 | facing 3 | b1 | b2 | b3 | x 9 (equality == same id and same metadata).
   piston: b1 extended. head: b2 sticky. moving: x = raw metadata. rail: x shape, b1 powered. slab: b2 top. gate: b2 open.
   leaves: b1 check_decay, b2 decayable. lever: x orientation (metadata 0..7), b1 powered. */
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
static inline BS HEADB(int sticky, int f) { return mk(T_HEAD, f, 0, sticky, 0); }
/* @ref C-only [H]: packs piston_extension[facing, type] */
static inline BS MOVINGB(int meta) { return mkx(T_MOVING, 0, 0, 0, 0, meta); }
/* @ref C-only [H]: Block is piston or sticky piston */
static inline int isPistonT(int t) { return t == T_PISTON || t == T_STICKY; }
/* rail shapes = metadata 0..9 [BlockBaseRailLogic] */
enum { RS_NS, RS_EW, RS_AE, RS_AW, RS_AN, RS_AS, RS_SE, RS_SW, RS_NW, RS_NE };
static const char *RSSTR[10] = {"north_south", "east_west", "ascending_east", "ascending_west", "ascending_north", "ascending_south",
  "south_east", "south_west", "north_west", "north_east"};
/* @ref C-only [H]: Block is one of the four rails */
static inline int isRailT(int t) { return t == T_RAIL || t == T_PRAIL || t == T_ARAIL || t == T_DRAIL; }
/* @ref C-only [H]: packs a rail state [shape, powered] */
static inline BS RAILB(int t, int sh, int pw) { return mkx(t, 0, pw, 0, 0, sh); }
/* @ref C-only [H]: sets the rail shape of a packed state */
static inline BS withShape(BS b, int sh) { return (b & ~((BS)511 << 12)) | (BS)sh << 12; }
/* @ref Java: [BlockRailBase:23-25] (no Lean model: linked directly) */
static inline int isAscending(int sh) { return sh >= RS_AE && sh <= RS_AS; }
/* lever orientations = metadata 0..7 (names as in the 1.8 model) */
static const char *LVSTR[8] = {"down_x", "east", "west", "south", "north", "up_z", "up_x", "down_z"};
/* @ref C-only [H]: packs a lever state [orientation, powered] */
static inline BS LEVERB(int o, int pw) { return mkx(T_LEVER, 0, pw, 0, 0, o); }
/* the block a lever of orientation o hangs on */
static const int LVDIR[8] = {D_UP, D_WEST, D_EAST, D_NORTH, D_SOUTH, D_DOWN, D_DOWN, D_UP};
/* horizontal facing <-> 2-bit metadata index (south, west, north, east) */
static const int HOR_DIR[4] = {D_SOUTH, D_WEST, D_NORTH, D_EAST};
static const int HOR_IDX[6] = {0, 0, 2, 0, 1, 3};
/* @ref Java: [World:260-273] (no Lean model: linked directly) */
static int metaOf(BS b) {
  switch (TY(b)) {
    case T_PISTON: case T_STICKY: return FA(b) | B1(b) << 3;
    case T_HEAD: return FA(b) | B2(b) << 3;
    case T_MOVING: return XV(b);
    case T_ANVIL: return HOR_IDX[FA(b)];
    case T_SLAB: return B2(b) << 3;
    case T_GATE: return HOR_IDX[FA(b)] | B2(b) << 2;
    case T_RAIL: return XV(b);
    case T_PRAIL: case T_ARAIL: case T_DRAIL: return XV(b) | B1(b) << 3;
    case T_LEAVES: return (B2(b) ? 0 : 4) | (B1(b) ? 8 : 0);
    case T_LEVER: return XV(b) | B1(b) << 3;
    default: return 0;
  }
}
/* @ref Java: [Chunk:306-389] (no Lean model: linked directly) */
static BS bsFrom(int t, int m) {
  switch (t) {
    case T_AIR: return AIR;
    case T_PISTON: case T_STICKY: return mk(t, m & 7, m >> 3 & 1, 0, 0);
    case T_HEAD: return mk(t, m & 7, 0, m >> 3 & 1, 0);
    case T_MOVING: return MOVINGB(m);
    case T_ANVIL: return mk(t, HOR_DIR[m & 3], 0, 0, 0);
    case T_SLAB: return mk(t, 0, 0, m >> 3 & 1, 0);
    case T_GATE: return mk(t, HOR_DIR[m & 3], 0, m >> 2 & 1, 0);
    case T_RAIL: return RAILB(t, m, 0);
    case T_PRAIL: case T_ARAIL: case T_DRAIL: return RAILB(t, m & 7, m >> 3 & 1);
    case T_LEAVES: return mk(t, 0, m >> 3 & 1, !(m & 4), 0);
    case T_LEVER: return LEVERB(m & 7, m >> 3 & 1);
    default: return (BS)t;
  }
}
/* @ref C-only [H]: state string exactly as oracle/WSim prints it (registry path + sorted properties) */
static void bsStr(BS b, char *o) { sprintf(o, "%d:%d", BID[TY(b)], metaOf(b)); }

/* Block facts of the 1.5 server (Block, Material) */
/* @ref Java: [Block:540-543] (no Lean model: linked directly) */
static inline int isNormalCube(BS b) {          /* Block.isNormalCube = material opaque && isFullCube && !canProvidePower */
  int t = TY(b);
  return t == T_SANDSTONE || t == T_NOTE || t == T_LAMP || t == T_LITLAMP || t == T_OBSID
      || t == T_SAND || t == T_DSLAB;
}
enum { PR_NORMAL, PR_DESTROY, PR_BLOCK };
/* @ref Java: [Block:959-961] [Material:100-102] [BlockRailBase:132-134] (no Lean model: linked directly) */
static inline int pushReaction(BS b) {          /* Block.getMobilityFlag: 0 normal, 1 destroy (leaves), 2 block (Material.piston / anvil); rails override to 0 [BlockRailBase] */
  int t = TY(b);
  if (isPistonT(t) || t == T_HEAD || t == T_MOVING || t == T_ANVIL) return PR_BLOCK;
  if (t == T_LEAVES || t == T_LEVER) return PR_DESTROY;
  return PR_NORMAL;
}
/* World.doesBlockHaveSolidTopSurface (DumpProps "top") */
/* @ref Java: [World:1576-1591] (no Lean model: linked directly) */
static inline int isTopSolid(BS b) {
  switch (TY(b)) {
    case T_SANDSTONE: case T_RSB: case T_NOTE: case T_LAMP: case T_LITLAMP: case T_OBSID:
    case T_SAND: case T_DSLAB: return 1;                                      /* opaque material && isFullCube */
    case T_SLAB: return B2(b);                                                /* BlockSlab HALF == TOP */
    default: return 0;                                                        /* pistons, heads: isFullCube false */
  }
}
/* Block.blockMaterial.isOpaque() && isFullCube() (wall connection) */
/* @ref Java: [World:1556-1559] (no Lean model: linked directly) */
static inline int opaqueFull(int t) {
  return t == T_SANDSTONE || t == T_RSB || t == T_NOTE || t == T_LAMP || t == T_LITLAMP || t == T_OBSID || t == T_SAND || t == T_DSLAB;
}
/* note instrument id of the block below (TileEntityNote.triggerNote: Material rock 1, sand 2, glass 3, wood 4; DumpProps "note") */
/* @ref Java: [BlockNote:10-20] (no Lean model: linked directly) */
static inline int noteIdOf(BS b) {
  switch (TY(b)) { case T_SANDSTONE: case T_OBSID: case T_WALL: return 1; case T_SAND: return 2;
                   case T_GLASS: return 3; case T_NOTE: case T_SLAB: case T_DSLAB: case T_GATE: return 4; default: return 0; }
}
/* @ref Java: [Block:584-586] (no Lean model: linked directly) */
static inline int hasTileEntity(int t) { return t == T_NOTE || t == T_MOVING; }   /* Block.hasTileEntity = ITileEntityProvider */
/* @ref Java: [Block:878-880] (no Lean model: linked directly) */
static inline int canProvidePowerT(int t) { return t == T_RSB || t == T_DRAIL || t == T_LEVER; }
/* getWeakPower / getStrongPower (side = direction from the asking block to this one) */
/* @ref Java: [Block:874-876] [BlockDetectorRail:43-45] [BlockLever:258-260] (no Lean model: linked directly) */
static inline int weakPower(BS b, int side) {
  int t = TY(b); (void)side;
  if (t == T_RSB) return 15;                                                    /* [BlockCompressedPowered] */
  if (t == T_DRAIL || t == T_LEVER) return B1(b) ? 15 : 0;                      /* [BlockRailDetector, BlockLever] */
  return 0;
}
/* @ref Java: [Block:885-887] [BlockDetectorRail:48-54] [BlockLever:263-287] (no Lean model: linked directly) */
static inline int strongPower(BS b, int side) {
  if (TY(b) == T_DRAIL) return B1(b) && side == D_UP ? 15 : 0;                  /* [BlockRailDetector] */
  if (TY(b) == T_LEVER) return B1(b) && side == opp(LVDIR[XV(b)]) ? 15 : 0;     /* [BlockLever]: into the block it hangs on */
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
/* TileEntity: TileEntityPiston [TileEntityPiston] or TileEntityNote [TileEntityNote] (note, previousRedstoneState) */
typedef struct {
  Pos pos; uint8_t kind, invalid, hasWorld;
  BS state; uint8_t facing, extending, source; float progress, lastProgress; int64_t lastTicked;
  uint8_t note, prevPowered;
} TE;
/* NextTickListEntry [NextTickListEntry] */
typedef struct { Pos pos; uint8_t blk; int64_t time; int32_t prio; int64_t id; } NTE;
/* BlockEventData [BlockEventData] */
typedef struct { Pos pos; uint8_t blk; int32_t id, param; } BEv;
typedef struct { BS bs; int32_t te; uint8_t airMeta; } Cell;   /* world + chunk TE map (TE index or -1); airMeta: metadata left on an air cell */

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
/* @ref Java: [World:139-160] (no Lean model: linked directly) */
static inline int validPos(St *s, Pos p) { int y = worldY(s, p); return y >= 0 && y < 256; }   /* !isOutsideBuildHeight [World] */
/* @ref C-only [H]: cell write access; records touched cells; a write outside the inner box region -> 254 */
static inline Cell *cmut(St *s, Pos p) {
  if (!s->touched[p]) { if (!inner(p)) OVF(s); s->touched[p] = 1; s->tlist[s->ntl++] = p; }
  return &s->cell[p];
}
/* @ref Java: [World:139-160] (no Lean model: linked directly) */
static inline BS get(St *s, Pos p) { return validPos(s, p) ? s->cell[p].bs : AIR; }   /* World.getBlockState [World] */
/* @ref C-only [H]: silent cell write (start states; the engine writes through setBlockState) */
static inline void writeCell(St *s, Pos p, BS v) { Cell *c = cmut(s, p); c->bs = v; c->airMeta = 0; }
/* World.getBlockMetadata of the cell, including what is left on air */
static int metaOf(BS b);
static inline int rawMeta(St *s, Pos p) { return !validPos(s, p) ? 0 : s->cell[p].bs == AIR ? s->cell[p].airMeta : metaOf(s->cell[p].bs); }
/* @ref C-only [H]: chunk tile-entity map lookup */
static inline int teAt(St *s, Pos p) { return s->cell[p].te; }
/* @ref C-only [H]: chunk tile-entity map write */
static inline void teSet(St *s, Pos p, int id) { cmut(s, p)->te = id; }

/* ------------------------------------------------------------------ redstone power [World] */
/* @ref Java: [World:2145-2148] [World:2150-2179] (no Lean model: linked directly) */
static int getStrongPowerAt(St *s, Pos p) {     /* World.getStrongPower(pos): D U N S W E, stop at 15 */
  int m = 0;
  for (int d = 0; d < 6; d++) { int v = strongPower(get(s, rel(p, d, 1)), d); if (v > m) m = v; if (m >= 15) return m; }
  return m;
}
/* @ref Java: [World:2185-2192] (no Lean model: linked directly) */
static int getRedstonePower(St *s, Pos p, int face) {
  BS b = get(s, p);
  return isNormalCube(b) ? getStrongPowerAt(s, p) : weakPower(b, face);
}
/* @ref Java: [World:2185-2192] (no Lean model: linked directly) */
static inline int isSidePowered(St *s, Pos p, int side) { return getRedstonePower(s, p, side) > 0; }
/* @ref Java: [World:2194-2208] (no Lean model: linked directly) */
static int isBlockPowered(St *s, Pos p) {
  for (int d = 0; d < 6; d++) if (getRedstonePower(s, rel(p, d, 1), d) > 0) return 1;
  return 0;
}

/* ------------------------------------------------------------------ forward declarations */
static int setBlockState(St *s, Pos p, BS st, int flags);
static int setMeta(St *s, Pos p, int meta, int flags);
static void neighborChanged(St *s, Pos p, int blk, Pos from);
static void notifyNeighbors(St *s, Pos p, int blk);
static int getTileEntity(St *s, Pos p);
static void removeTileEntity(St *s, Pos p);
static void setTileEntity(St *s, Pos p, int te);
static void scheduleUpdate(St *s, Pos p, int blk, int delay);
static int isUpdateScheduled(St *s, Pos p, int blk);
static void addBlockEvent(St *s, Pos p, int blk, int id, int param);
static void blockTickDispatch(St *s, Pos p, BS st);
static void entityPhase(St *s);
static void pistonLaunch(St *s, int te, float v1, float v2);   /* TileEntityPiston.launchWithSlimeBlock: entity side (ument.h) */
static void fallingBlockSpawn(St *s, Pos p, BS st);
static void tntPrimeAt(St *s, Pos p);
/* @ref C-only [H]: update recursion depth counter (deeper than MAXDEPTH -> 253: Java would overflow its stack) */
static inline void enter(St *s) { if (++s->depth > MAXDEPTH) OOSW(s, "update depth"); }
/* @ref C-only [H]: decrements the recursion depth counter */
static inline void leave(St *s) { s->depth--; }

/* ------------------------------------------------------------------ tile entities [World:1293-1300, World:1749-1818, Chunk:687-731] */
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
/* @ref Java: [World:1471-1505] (no Lean model: linked directly) */
static int pendingTEAt(St *s, Pos p) {          /* getPendingTileEntityAt [World] */
  for (int i = 0; i < s->nadded; i++) { TE *t = &s->tes[s->added[i]]; if (!t->invalid && t->pos == p) return s->added[i]; }
  return -1;
}
/* @ref Java: [World:1120-1126] [World:1507-1532] (no Lean model: linked directly) */
static void worldAddTE(St *s, int id) {         /* World.addTileEntity [World]: ArrayList.add */
  listAdd(s, s->loaded, &s->nloaded, id);
}
/* @ref Java: [Chunk:544-558] (no Lean model: linked directly) */
static void chunkAddTE(St *s, Pos p, int id) {  /* Chunk.addTileEntity(pos, te) [Chunk] */
  TE *t = &s->tes[id]; t->hasWorld = 1; t->pos = p;
  if (hasTileEntity(TY(get(s, p)))) {
    int old = teAt(s, p); if (old >= 0) s->tes[old].invalid = 1;
    t->invalid = 0; teSet(s, p, id);
  }
}
/* @ref Java: [Chunk:560-568] (no Lean model: linked directly) */
static void chunkRemoveTE(St *s, Pos p) {       /* Chunk.removeTileEntity [Chunk] */
  int old = teAt(s, p);
  if (old >= 0) { teSet(s, p, -1); s->tes[old].invalid = 1; }
}
/* @ref Java: [Chunk:509-532] (no Lean model: linked directly) */
static int chunkGetTE(St *s, Pos p) {
  int id = teAt(s, p);
  if (id < 0) {
    if (TY(get(s, p)) == T_NOTE) { setTileEntity(s, p, newTE(s, TE_NOTE, p)); id = teAt(s, p); }   /* createNewTileEntity: note only (moving piston: null) */
  } else if (s->tes[id].invalid) { teSet(s, p, -1); return -1; }
  return id;
}
/* @ref Java: [World:1471-1505] (no Lean model: linked directly) */
static int getTileEntity(St *s, Pos p) {        /* World.getTileEntity [World] */
  if (!validPos(s, p)) return -1;
  int id = -1;
  if (s->processing) id = pendingTEAt(s, p);
  if (id < 0) id = chunkGetTE(s, p);
  if (id < 0) id = pendingTEAt(s, p);
  return id;
}
/* @ref Java: [World:1507-1532] (no Lean model: linked directly) */
static void setTileEntity(St *s, Pos p, int id) {   /* World.setTileEntity [World] */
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
/* @ref Java: [World:1534-1550] (no Lean model: linked directly) */
static void removeTileEntity(St *s, Pos p) {    /* World.removeTileEntity [World] */
  int id = getTileEntity(s, p);
  if (id >= 0 && s->processing) {
    s->tes[id].invalid = 1; listRemove(s->added, &s->nadded, id);
  } else {
    if (id >= 0) { listRemove(s->added, &s->nadded, id); listRemove(s->loaded, &s->nloaded, id); }
    chunkRemoveTE(s, p);
  }
}

/* ------------------------------------------------------------------ scheduled ticks [WorldServer] */
/* @ref Java: [WorldServer:245-248] (no Lean model: linked directly) */
static int isUpdateScheduled(St *s, Pos p, int blk) {
  for (int i = 0; i < s->npend; i++) if (s->pend[i].pos == p && s->pend[i].blk == blk) return 1;
  return 0;
}
/* @ref Java: [WorldServer:251-253] [WorldServer:256-285] (no Lean model: linked directly) */
static void scheduleUpdate(St *s, Pos p, int blk, int delay) {   /* updateBlockTick(pos, block, delay, 0) */
  if (!validPos(s, p)) return;                                     /* isBlockLoaded */
  if (isUpdateScheduled(s, p, blk)) { s->tickIds++; return; }      /* the entry got an id anyway */
  if (s->npend >= MAXTK) OVF(s);
  NTE e = {p, (uint8_t)blk, delay + s->totalTime, 0, s->tickIds++};
  s->pend[s->npend++] = e;
}
/* @ref Java: [NextTickListEntry:44-56] (no Lean model: linked directly) */
static int nteLess(const NTE *a, const NTE *b) {   /* compareTo [NextTickListEntry] */
  if (a->time != b->time) return a->time < b->time;
  if (a->prio != b->prio) return a->prio < b->prio;
  return a->id < b->id;
}
/* @ref Java: [WorldServer:319-380] (no Lean model: linked directly) */
static void tickUpdates(St *s) {
  int n = s->npend; if (n > 1000) n = 1000;                         /* [WorldServer] */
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

/* ------------------------------------------------------------------ block events [WorldServer] */
/* @ref Java: [WorldServer:627-637] (no Lean model: linked directly) */
static void addBlockEvent(St *s, Pos p, int blk, int id, int param) {
  int c = s->evCur;
  for (int i = 0; i < s->nev[c]; i++) { BEv *e = &s->ev[c][i]; if (e->pos == p && e->id == id && e->param == param && e->blk == blk) return; }
  if (s->nev[c] >= MAXEV) OVF(s);
  BEv e = {p, (uint8_t)blk, id, param}; s->ev[c][s->nev[c]++] = e;
}
static int eventReceived(St *s, Pos p, BS st, int id, int param);
/* @ref Java: [WorldServer:639-661] [WorldServer:663-668] (no Lean model: linked directly) */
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

/* ------------------------------------------------------------------ World.setBlockAndMetadataWithNotify / Chunk.setBlockIDWithMetadata */
static void breakBlock(St *s, Pos p, BS old);
static void onBlockAdded(St *s, Pos p, BS st);
/* @ref Java: [World:217-251] [Chunk:306-389] (no Lean model: linked directly) */
static int setBlockState(St *s, Pos p, BS st, int flags) {
  if (!validPos(s, p)) return 0;
  BS old = get(s, p);
  if (old == st && !(old == AIR && s->cell[p].airMeta)) return 0;    /* same id and metadata */
  int ob = TY(old), nb = TY(st);
  writeCell(s, p, bsFrom(nb, metaOf(old)));                          /* id is written first, the old metadata stays during breakBlock */
  if (ob != T_AIR) breakBlock(s, p, old);                            /* also when only the metadata differs */
  if (TY(get(s, p)) != nb) return 0;
  writeCell(s, p, st);
  if (nb != T_AIR) {
    onBlockAdded(s, p, st);
    if (hasTileEntity(nb)) (void)chunkGetTE(s, p);
  } else if (hasTileEntity(ob)) (void)chunkGetTE(s, p);
  if (flags & 1) notifyNeighbors(s, p, ob);                          /* old block id */
  return 1;
}
/* @ref Java: [World:275-304] [Chunk:391-414] (no Lean model: linked directly) */
static int setMeta(St *s, Pos p, int meta, int flags) {   /* metadata only: no breakBlock, no onBlockAdded */
  if (!validPos(s, p)) return 0;
  BS old = get(s, p), st = bsFrom(TY(old), meta);
  if (rawMeta(s, p) == meta) return 0;
  writeCell(s, p, st);
  if (st == AIR) cmut(s, p)->airMeta = (uint8_t)meta;               /* air keeps the metadata [Chunk.setBlockMetadata] */
  if (flags & 1) notifyNeighbors(s, p, TY(st));
  return 1;
}
/* @ref Java: [World:306-308] (no Lean model: linked directly) */
static inline int setBlockToAir(St *s, Pos p) { return setBlockState(s, p, AIR, 3); }
/* @ref Java: [World:361-368] (no Lean model: linked directly) */
static void notifyNeighbors(St *s, Pos p, int blk) {   /* notifyNeighborsOfStateChange [World] */
  for (int i = 0; i < 6; i++) neighborChanged(s, rel(p, NB_ORDER[i], 1), blk, p);
}
/* ------------------------------------------------------------------ pistons */
/* @ref Java: [BlockPistonBase:70-94] (no Lean model: linked directly) */
static int shouldBeExtended(St *s, Pos p, int f) {   /* [BlockPistonBase] (quasiConnectivity default true) */
  for (int d = 0; d < 6; d++) if (d != f && isSidePowered(s, rel(p, d, 1), d)) return 1;
  if (isSidePowered(s, p, D_DOWN)) return 1;
  Pos u = rel(p, D_UP, 1);
  for (int d = 0; d < 6; d++) if (d != D_DOWN && isSidePowered(s, rel(u, d, 1), d)) return 1;
  return 0;
}
/* @ref Java: [BlockPistonBase:254-280] (no Lean model: linked directly) */
static int canPush(BS st, int destroy) {
  int t = TY(st);
  if (t == T_OBSID) return 0;
  if (!isPistonT(t)) {
    if (t == T_MOVING) return 0;                                     /* hardness -1 */
    switch (pushReaction(st)) {
      case PR_BLOCK: return 0;
      case PR_DESTROY: return destroy;
      default: break;
    }
  } else if (B1(st)) return 0;
  return !hasTileEntity(t);
}
/* @ref Java: [BlockPistonBase:282-313] (no Lean model: linked directly) */
static int canExtend(St *s, Pos p, int f) {   /* push limit 12 */
  Pos q = rel(p, f, 1);
  for (int i = 0; i < 13; i++) {
    int y = worldY(s, q);
    if (y <= 0 || y >= 255) return 0;
    BS st = get(s, q);
    if (st == AIR) break;
    if (!canPush(st, 1)) return 0;
    if (pushReaction(st) == PR_DESTROY) break;
    if (i == 12) return 0;
    q = rel(q, f, 1);
  }
  return 1;
}
/* @ref Java: [BlockPistonBase:54-68] (no Lean model: linked directly) */
static void checkForMove(St *s, Pos p, BS st) {
  int f = FA(st), want = shouldBeExtended(s, p, f), ext = B1(st);
  if (want && !ext) { if (canExtend(s, p, f)) addBlockEvent(s, p, TY(st), 0, f); }
  else if (!want && ext) { setMeta(s, p, f, 2); addBlockEvent(s, p, TY(st), 1, f); }   /* the base is retracted at once */
}
/* @ref Java: [BlockPistonBase:315-395] (no Lean model: linked directly) */
static int tryExtend(St *s, Pos p, int f, int sticky) {
  Pos q = rel(p, f, 1);
  for (int n = 0; n < 13; ) {
    int y = worldY(s, q);
    if (y <= 0 || y >= 255) return 0;
    BS st = get(s, q);
    if (st == AIR) break;
    if (!canPush(st, 1)) return 0;
    if (pushReaction(st) != PR_DESTROY) {
      if (n == 12) return 0;
      q = rel(q, f, 1); n++;
    } else { setBlockToAir(s, q); break; }                            /* drops ignored */
  }
  Pos far = q; int rec[16], k = 0;
  while (q != p) {                                                    /* far end first; each source is read when its slot is written */
    Pos b = rel(q, opp(f), 1); BS st = get(s, b);
    if (k >= 16) OOSW(s, "piston line");
    if (TY(st) == (sticky ? T_STICKY : T_PISTON) && b == p) {
      setBlockState(s, q, MOVINGB(f | sticky << 3), 4);
      setTileEntity(s, q, newPistonTE(s, HEADB(sticky, f), f, 1, 0));
    } else {
      setBlockState(s, q, MOVINGB(metaOf(st)), 4);
      setTileEntity(s, q, newPistonTE(s, st, f, 1, 0));
    }
    rec[k++] = TY(st); q = b;
  }
  q = far; k = 0;
  while (q != p) { Pos b = rel(q, opp(f), 1); notifyNeighbors(s, b, rec[k++]); q = b; }
  return 1;
}
static void clearPistonTE(St *s, int id);
/* @ref Java: [BlockPistonBase:97-170] (no Lean model: linked directly) */
static int pistonEvent(St *s, Pos p, BS st, int id, int param) {
  int f = param & 7, sticky = TY(st) == T_STICKY;                    /* the direction is the event parameter */
  int want = shouldBeExtended(s, p, f);
  if (want && id == 1) { setMeta(s, p, f | 8, 2); return 0; }
  if (!want && id == 0) return 0;
  if (id == 0) {
    if (!tryExtend(s, p, f, sticky)) return 0;
    setMeta(s, p, f | 8, 2);
  } else if (id == 1) {
    int t1 = getTileEntity(s, rel(p, f, 1));
    if (t1 >= 0 && s->tes[t1].kind == TE_PISTON) clearPistonTE(s, t1);
    setBlockState(s, p, MOVINGB(f), 3);
    setTileEntity(s, p, newPistonTE(s, PISTONB(sticky, f, 0), f, 0, 1));
    if (sticky) {
      Pos q = rel(p, f, 2); BS qs = get(s, q); int flag = 0;
      if (TY(qs) == T_MOVING) {
        int t = getTileEntity(s, q);
        if (t >= 0 && s->tes[t].kind == TE_PISTON && s->tes[t].facing == f && s->tes[t].extending) { clearPistonTE(s, t); flag = 1; }
      }
      if (flag || qs == AIR || !canPush(qs, 0) || (pushReaction(qs) != PR_NORMAL && !isPistonT(TY(qs)))) {
        if (!flag) setBlockToAir(s, rel(p, f, 1));
      } else {
        Pos h = rel(p, f, 1);
        setBlockState(s, h, MOVINGB(metaOf(qs)), 3);
        setTileEntity(s, h, newPistonTE(s, qs, f, 0, 0));
        setBlockToAir(s, q);
      }
    } else setBlockToAir(s, rel(p, f, 1));
  }
  return 1;
}
/* @ref Java: [TileEntityPiston:79-89] (no Lean model: linked directly) */
static void clearPistonTE(St *s, int id) {   /* TileEntityPiston.clearPistonTileEntity */
  TE *t = &s->tes[id];
  if (t->lastProgress < 1.0f && t->hasWorld) {
    t->progress = 1.0f; t->lastProgress = t->progress;
    Pos p = t->pos;
    removeTileEntity(s, p);
    s->tes[id].invalid = 1;
    if (TY(get(s, p)) == T_MOVING) { BS ps = s->tes[id].state; setBlockState(s, p, ps, 3); neighborChanged(s, p, TY(ps), p); }
  }
}
/* @ref Java: [TileEntityPiston:92-112] (no Lean model: linked directly) */
static void pistonTEUpdate(St *s, int id) {   /* TileEntityPiston.update */
  TE *t = &s->tes[id];
  t->lastProgress = t->progress;
  if (t->lastProgress >= 1.0f) {
    pistonLaunch(s, id, 1.0f, 0.25f);                                  /* */
    t = &s->tes[id];
    Pos p = t->pos;
    removeTileEntity(s, p);
    s->tes[id].invalid = 1;
    if (TY(get(s, p)) == T_MOVING) { BS ps = s->tes[id].state; setBlockState(s, p, ps, 3); neighborChanged(s, p, TY(ps), p); }
  } else {
    t->progress += 0.5f;                                               /* */
    if (t->progress >= 1.0f) t->progress = 1.0f;
    if (t->extending) pistonLaunch(s, id, t->progress, t->progress - t->lastProgress + 0.0625f);   /* */
  }
}

/* ------------------------------------------------------------------ dispatch */
/* @ref Java: [BlockWall:81-89] (no Lean model: linked directly) */
static int wallConnects(St *s, Pos q) {   /* BlockWall.canConnectTo [BlockWall]: wall, fence gate, or opaque full cube (not gourd) */
  int t = TY(get(s, q));
  return t == T_WALL || t == T_GATE || opaqueFull(t);
}
/* ------------------------------------------------------------------ rails [BlockRailBase:19-540, BlockRail:10-45, BlockRailPowered:12-192, BlockRailDetector:23-195] */
typedef struct { Pos pos; BS st; int straight; int n; Pos c[6]; } Rail;   /* BlockRailBase.Rail; straight = BlockRailBase.isPowered */
/* @ref Java: [BlockBaseRailLogic:33-66] (no Lean model: linked directly) */
static void railConns(Rail *r, int sh) {   /* updateConnectedRails */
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
/* @ref Java: [BlockBaseRailLogic:14-31] (no Lean model: linked directly) */
static void railInit(Rail *r, Pos p, BS st) { r->pos = p; r->st = st; r->straight = TY(st) != T_RAIL; railConns(r, XV(st)); }
/* @ref Java: [BlockBaseRailLogic:79-87] (no Lean model: linked directly) */
static int findRailAt(St *s, Pos q, Rail *o) {   /* */
  BS b = get(s, q); if (isRailT(TY(b))) { railInit(o, q, b); return 1; }
  Pos u = rel(q, D_UP, 1); b = get(s, u); if (isRailT(TY(b))) { railInit(o, u, b); return 1; }
  Pos d = rel(q, D_DOWN, 1); b = get(s, d); if (isRailT(TY(b))) { railInit(o, d, b); return 1; }
  return 0;
}
/* @ref C-only [H]: same x and z of two grid indices */
static inline int sameXZ(Pos a, Pos b) { return (a - b) % (BX * BZ) == 0; }
/* @ref Java: [BlockBaseRailLogic:101-110] (no Lean model: linked directly) */
static int railConnectedTo(const Rail *r, Pos q) { for (int i = 0; i < r->n; i++) if (sameXZ(r->c[i], q)) return 1; return 0; }
/* @ref Java: [BlockBaseRailLogic:68-77] (no Lean model: linked directly) */
static void railRemoveSoft(St *s, Rail *r) {   /* */
  for (int i = 0; i < r->n; i++) {
    Rail f;
    if (findRailAt(s, r->c[i], &f) && railConnectedTo(&f, r->pos)) r->c[i] = f.pos;
    else { memmove(r->c + i, r->c + i + 1, sizeof(Pos) * (size_t)(r->n - i - 1)); r->n--; i--; }
  }
}
/* @ref C-only [H]: BlockRailBase.isRailBlock(world, pos) */
static inline int isRailAt(St *s, Pos q) { return isRailT(TY(get(s, q))); }
/* @ref Java: [BlockBaseRailLogic:79-87] (no Lean model: linked directly) */
static int railHasRailAt(St *s, Pos q) { return isRailAt(s, q) || isRailAt(s, rel(q, D_UP, 1)) || isRailAt(s, rel(q, D_DOWN, 1)); }
/* @ref Java: [BlockBaseRailLogic:123-142] (no Lean model: linked directly) */
static int railCountAdjacent(St *s, const Rail *r) {
  int i = 0; for (int d = D_NORTH; d <= D_EAST; d++) if (railHasRailAt(s, rel(r->pos, d, 1))) i++;
  return i;
}
/* @ref Java: [BlockBaseRailLogic:144-152] (no Lean model: linked directly) */
static int railCanConnectTo(const Rail *r, const Rail *o) { return railConnectedTo(r, o->pos) || r->n != 2; }
/* @ref Java: [BlockBaseRailLogic:154-217] (no Lean model: linked directly) */
static void railConnectTo(St *s, Rail *r, const Rail *o) {   /* */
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
  setMeta(s, r->pos, r->straight ? (metaOf(get(s, r->pos)) & 8) | dir : dir, 3);
}
/* @ref Java: [BlockBaseRailLogic:219-227] (no Lean model: linked directly) */
static int railHasNeighborRail(St *s, const Rail *r, Pos q) {   /* */
  Rail f; if (!findRailAt(s, q, &f)) return 0;
  railRemoveSoft(s, &f);
  return railCanConnectTo(&f, r);
}
/* @ref Java: [BlockBaseRailLogic:229-350] (no Lean model: linked directly) */
static BS railPlace(St *s, Rail *r, int powered, int initial) {   /* place */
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
  int cur = metaOf(get(s, p)), meta = r->straight ? (cur & 8) | dir : dir;
  if (initial || cur != meta) {
    setMeta(s, p, meta, 3);
    for (int i = 0; i < r->n; i++) {
      Rail o;
      if (findRailAt(s, r->c[i], &o)) { railRemoveSoft(s, &o); if (railCanConnectTo(&o, r)) railConnectTo(s, &o, r); }
    }
  }
  return r->st;
}
/* @ref Java: [BlockRailBase:125-129] (no Lean model: linked directly) */
static BS railUpdateDir(St *s, Pos p, BS st, int initial) { Rail r; railInit(&r, p, st); return railPlace(s, &r, isBlockPowered(s, p), initial); }
static int poweredSame(St *s, Pos q, int fwd, int dist, int dir, int t);
/* @ref Java: [BlockRailPowered:8-76] (no Lean model: linked directly) */
static int poweredFind(St *s, Pos p, BS st, int fwd, int dist) {   /* findPoweredRailSignal [BlockRailPowered], distance limit 8 */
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
/* @ref Java: [BlockRailPowered:78-101] (no Lean model: linked directly) */
static int poweredSame(St *s, Pos q, int fwd, int dist, int dir, int t) {   /* isSameRailWithPower */
  BS b = get(s, q); if (TY(b) != t) return 0;
  int sh = XV(b);
  if (dir == RS_EW && (sh == RS_NS || sh == RS_AN || sh == RS_AS)) return 0;
  if (dir == RS_NS && (sh == RS_EW || sh == RS_AE || sh == RS_AW)) return 0;
  if (!B1(b)) return 0;
  return isBlockPowered(s, q) ? 1 : poweredFind(s, q, b, fwd, dist + 1);
}
static void stateNeighborChanged(St *s, BS st, Pos p, int blk, Pos from);
/* @ref Java: [BlockRailBase:84-120] [BlockRail:9-13] [BlockRailPowered:104-122] (no Lean model: linked directly) */
static void railUpdateState(St *s, BS st, Pos p, int blk) {
  int t = TY(st);
  if (t == T_RAIL) {                                                   /* [BlockRail] */
    Rail r; railInit(&r, p, st);
    if (canProvidePowerT(blk) && railCountAdjacent(s, &r) == 3) railUpdateDir(s, p, st, 0);
  } else if (t == T_PRAIL || t == T_ARAIL) {                           /* [BlockRailPowered] */
    int flag = B1(st);
    int flag1 = isBlockPowered(s, p) || poweredFind(s, p, st, 1, 0) || poweredFind(s, p, st, 0, 0);
    if (flag1 != flag) {
      setMeta(s, p, XV(st) | flag1 << 3, 3);
      notifyNeighbors(s, rel(p, D_DOWN, 1), t);
      if (isAscending(XV(st))) notifyNeighbors(s, rel(p, D_UP, 1), t);
    }
  }
}
static int detectorHasCart(St *s, Pos p);
/* @ref Java: [BlockDetectorRail:56-86] (no Lean model: linked directly) */
static void detectorUpdate(St *s, Pos p, BS st) {   /* updatePoweredState [BlockRailDetector] */
  (void)st;                                                   /* the metadata is read from the cell: the rail may have popped */
  int m = rawMeta(s, p), flag = (m & 8) != 0, flag1 = detectorHasCart(s, p);
  if (flag1 != flag) {
    setMeta(s, p, flag1 ? m | 8 : m & 7, 3);
    notifyNeighbors(s, p, T_DRAIL);
    notifyNeighbors(s, rel(p, D_DOWN, 1), T_DRAIL);
  }
  if (flag1) scheduleUpdate(s, p, T_DRAIL, 20);
}
/* BlockLever.canPlaceBlockAt: some neighbour can hold it */
/* @ref Java: [BlockLever:45-57] (no Lean model: linked directly) */
static int leverCanStay(St *s, Pos p) {
  if (isNormalCube(get(s, rel(p, D_WEST, 1))) || isNormalCube(get(s, rel(p, D_EAST, 1))) || isNormalCube(get(s, rel(p, D_NORTH, 1)))
      || isNormalCube(get(s, rel(p, D_SOUTH, 1)))) return 1;
  return isTopSolid(get(s, rel(p, D_DOWN, 1))) || isNormalCube(get(s, rel(p, D_UP, 1)));
}
/* BlockLever.onNeighborBlockChange: pops off when nothing can hold it, or its own support is gone */
/* @ref Java: [BlockLever:131-172] [BlockLever:174-182] (no Lean model: linked directly) */
static void leverNeighborChanged(St *s, Pos p) {
  if (!leverCanStay(s, p)) { setBlockToAir(s, p); return; }
  BS cur = get(s, p); int o = metaOf(cur) & 7;
  Pos q = rel(p, LVDIR[o], 1);
  if (!(LVDIR[o] == D_DOWN ? isTopSolid(get(s, q)) : isNormalCube(get(s, q)))) setBlockToAir(s, p);
}
/* the two notifications of a lever toggle / removal: around the lever and around its support */
/* @ref Java: [BlockLever:235-255] (no Lean model: linked directly) */
static void leverNotify(St *s, Pos p, int o) {
  notifyNeighbors(s, p, T_LEVER);
  notifyNeighbors(s, rel(p, LVDIR[o], 1), T_LEVER);
}
/* BlockLever.onBlockActivated (a player's right click); no effect if p holds no lever */
/* @ref Java: [BlockLever:206-232] (no Lean model: linked directly) */
static void leverUse(St *s, Pos p) {
  BS b = get(s, p);
  if (TY(b) != T_LEVER) return;
  int o = XV(b);
  setMeta(s, p, o | !B1(b) << 3, 3);
  leverNotify(s, p, o);
}
/* @ref Java: [World:396-420] (no Lean model: linked directly) */
static void neighborChanged(St *s, Pos p, int blk, Pos from) { stateNeighborChanged(s, get(s, p), p, blk, from); }   /* World.neighborChanged */
/* @ref Java: [BlockPistonBase:41-45] [BlockPistonExtension:131-140] [BlockPistonMoving:81-84] [BlockRedstoneLight:28-36] [BlockTNT:21-26] [BlockFenceGate:82-96] [BlockSand:23-25] [BlockNote:10-20] (no Lean model: linked directly) */
static void stateNeighborChanged(St *s, BS st, Pos p, int blk, Pos from) {   /* IBlockState.neighborChanged */
  enter(s);
  switch (TY(st)) {
    case T_PISTON: case T_STICKY: checkForMove(s, p, st); break;
    case T_LEVER: leverNeighborChanged(s, p); break;                 /* [BlockLever] */
    case T_HEAD: {                                                   /* [BlockPistonExtension] */
      Pos b = rel(p, opp(FA(st)), 1); BS bs = get(s, b);
      if (!isPistonT(TY(bs))) setBlockToAir(s, p);
      else checkForMove(s, b, bs);
      break; }
    case T_MOVING: (void)getTileEntity(s, p); break;                 /* [BlockPistonMoving] */
    case T_NOTE: {                                                   /* [BlockNote] (noteBlockImitationOf1_13 false) */
      int pw = isBlockPowered(s, p); int t = getTileEntity(s, p);
      if (t >= 0 && s->tes[t].kind == TE_NOTE && s->tes[t].prevPowered != pw) {
        if (pw && get(s, rel(p, D_UP, 1)) == AIR) addBlockEvent(s, p, T_NOTE, noteIdOf(get(s, rel(p, D_DOWN, 1))), s->tes[t].note);   /* triggerNote (sound only) */
        s->tes[t].prevPowered = (uint8_t)pw;
      }
      break; }
    case T_LAMP: if (isBlockPowered(s, p)) setBlockState(s, p, (BS)T_LITLAMP, 2); break;       /* [BlockRedstoneLight] */
    case T_LITLAMP: if (!isBlockPowered(s, p)) scheduleUpdate(s, p, T_LITLAMP, 4); break;
    case T_GATE: {                                                   /* [BlockFenceGate.onNeighborBlockChange]: b2 open */
      int pw = isBlockPowered(s, p);
      if (pw || canProvidePowerT(blk)) {
        if (pw && !B2(st)) setMeta(s, p, metaOf(st) | 4, 2);
        else if (!pw && B2(st)) setMeta(s, p, metaOf(st) & ~4, 2);
      }
      break; }
    case T_SAND: case T_ANVIL: scheduleUpdate(s, p, TY(st), 2); break;   /* [BlockFalling] */
    case T_TNT: if (isBlockPowered(s, p)) { tntPrimeAt(s, p); setBlockToAir(s, p); } break;   /* [BlockTNT] */
    case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL: {         /* [BlockRailBase] */
      int sh = XV(st), flag = !isTopSolid(get(s, rel(p, D_DOWN, 1)));
      if (sh == RS_AE && !isTopSolid(get(s, rel(p, D_EAST, 1)))) flag = 1;
      else if (sh == RS_AW && !isTopSolid(get(s, rel(p, D_WEST, 1)))) flag = 1;
      else if (sh == RS_AN && !isTopSolid(get(s, rel(p, D_NORTH, 1)))) flag = 1;
      else if (sh == RS_AS && !isTopSolid(get(s, rel(p, D_SOUTH, 1)))) flag = 1;
      if (flag) setBlockToAir(s, p);
      else railUpdateState(s, st, p, blk);
      break; }
    default: break;
  }
  leave(s);
  (void)from;
}
/* @ref Java: [Block:640-641] [BlockPistonExtension:16-30] [BlockPistonMoving:21-28] [BlockRailBase:137-152] [BlockLeaves:20-36] (no Lean model: linked directly) */
static void breakBlock(St *s, Pos p, BS old) {
  enter(s);
  switch (TY(old)) {
    case T_MOVING: {                                                 /* [BlockPistonMoving] */
      int t = getTileEntity(s, p);
      if (t >= 0 && s->tes[t].kind == TE_PISTON) clearPistonTE(s, t); else removeTileEntity(s, p);
      break; }
    case T_NOTE: removeTileEntity(s, p); break;                      /* BlockContainer.breakBlock */
    case T_HEAD: {                                                   /* [BlockPistonExtension] */
      Pos b = rel(p, opp(FA(old)), 1); BS bs = get(s, b);
      if (isPistonT(TY(bs)) && B1(bs)) setBlockToAir(s, b);
      break; }
    case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL:          /* [BlockRailBase] */
      if (isAscending(XV(old))) notifyNeighbors(s, rel(p, D_UP, 1), TY(old));
      if (TY(old) != T_RAIL) { notifyNeighbors(s, p, TY(old)); notifyNeighbors(s, rel(p, D_DOWN, 1), TY(old)); }
      break;
    case T_LEVER: if (B1(old)) leverNotify(s, p, XV(old)); break;    /* [BlockLever] */
    case T_LEAVES:                                                   /* [BlockLeaves] */
      for (int a = -1; a <= 1; a++) for (int b = -1; b <= 1; b++) for (int c = -1; c <= 1; c++) {
        Pos q = p + a * OFF[D_EAST] + b * OFF[D_UP] + c * OFF[D_SOUTH]; BS qs = get(s, q);
        if (TY(qs) == T_LEAVES) setMeta(s, q, metaOf(qs) | 8, 4);
      }
      break;
    default: break;
  }
  leave(s);
}
/* @ref Java: [BlockPistonBase:48-52] [BlockRedstoneLight:17-25] [BlockTNT:12-18] [BlockSand:18-20] [BlockRailBase:74-81] (no Lean model: linked directly) */
static void onBlockAdded(St *s, Pos p, BS st) {
  enter(s);
  switch (TY(st)) {
    case T_PISTON: case T_STICKY: if (getTileEntity(s, p) < 0) checkForMove(s, p, st); break;   /* [BlockPistonBase] */
    case T_LAMP: if (isBlockPowered(s, p)) setBlockState(s, p, (BS)T_LITLAMP, 2); break;          /* [BlockRedstoneLight] */
    case T_LITLAMP: if (!isBlockPowered(s, p)) scheduleUpdate(s, p, T_LITLAMP, 4); break;     /* same code as the unlit lamp */
    case T_SAND: case T_ANVIL: scheduleUpdate(s, p, TY(st), 2); break;                             /* [BlockFalling] */
    case T_TNT: if (isBlockPowered(s, p)) { tntPrimeAt(s, p); setBlockToAir(s, p); } break;      /* [BlockTNT] */
    case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL: {                                     /* [BlockRailBase] */
      BS st2 = railUpdateDir(s, p, st, 1);
      if (TY(st) != T_RAIL) { BS cur = get(s, p); stateNeighborChanged(s, TY(cur) == TY(st) ? cur : st2, p, TY(st), p); }
      if (TY(st) == T_DRAIL) detectorUpdate(s, p, get(s, p)); /* also when the rail just popped */                                         /* [BlockRailDetector] */
      break; }
    default: break;
  }
  leave(s);
}
/* @ref Java: [BlockSand:28-32] [BlockSand:34-53] [BlockRedstoneLight:39-43] [BlockDetectorRail:33-40] (no Lean model: linked directly) */
static void blockTickDispatch(St *s, Pos p, BS st) {   /* Block.updateTick */
  enter(s);
  switch (TY(st)) {
    case T_LITLAMP: if (!isBlockPowered(s, p)) setBlockState(s, p, (BS)T_LAMP, 2); break;          /* [BlockRedstoneLight] */
    case T_SAND: case T_ANVIL:                                                                     /* checkFallable [BlockFalling] */
      if (get(s, rel(p, D_DOWN, 1)) == AIR && worldY(s, p) >= 0) fallingBlockSpawn(s, p, st);
      break;
    case T_DRAIL: if (B1(st)) detectorUpdate(s, p, st); break;                                    /* [BlockRailDetector] */
    default: break;
  }
  leave(s);
}
/* @ref Java: [BlockNote:53-75] [BlockPistonBase:97-170] (no Lean model: linked directly) */
static int eventReceived(St *s, Pos p, BS st, int id, int param) {
  int r = 0;
  enter(s);
  switch (TY(st)) {
    case T_PISTON: case T_STICKY: r = pistonEvent(s, p, st, id, param); break;
    case T_NOTE: r = 1; break;                                       /* sound + particle only [BlockNote] */
    default: break;
  }
  leave(s);
  return r;
}

#include "ument.h"

/* ------------------------------------------------------------------ tile-entity phase [World.updateEntities] */
/* @ref Java: [World:974-1118] (no Lean model: linked directly) */
static void tileEntityPhase(St *s) {
  s->processing = 1;
  for (int i = 0; i < s->nloaded; ) {                               /* one list: pistons and note blocks */
    int id = s->loaded[i]; TE *t = &s->tes[id];
    if (!t->invalid && t->hasWorld && validPos(s, t->pos) && t->kind == TE_PISTON) pistonTEUpdate(s, id);
    t = &s->tes[id];
    if (t->invalid) {
      memmove(s->loaded + i, s->loaded + i + 1, (size_t)(s->nloaded - i - 1) * sizeof *s->loaded); s->nloaded--;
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

/* ------------------------------------------------------------------ server tick [WorldServer:156-202, MinecraftServer:545-613] */
/* @ref Java: [WorldServer:69-115] [World:974-1118] (no Lean model: linked directly) */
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
  for (int i = 0; i < s->ntl; i++) { s->cell[s->tlist[i]].bs = AIR; s->cell[s->tlist[i]].te = -1; s->cell[s->tlist[i]].airMeta = 0; s->touched[s->tlist[i]] = 0; }
  static int first = 1;
  if (first) { for (long i = 0; i < NCELL; i++) { s->cell[i].bs = AIR; s->cell[i].te = -1; } first = 0; }
  s->ntl = 0; s->ox = ox; s->oy = oy; s->oz = oz;
  s->totalTime = 0; s->npend = s->nthis = 0; s->tickIds = 0; s->nev[0] = s->nev[1] = 0; s->evCur = 0;
  s->ntes = s->nloaded = s->nadded = 0; s->processing = 0; s->depth = 0;
  entReset(s);
}
#endif
