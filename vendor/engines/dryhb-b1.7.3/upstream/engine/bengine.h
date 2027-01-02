/* bengine.h: MC Beta 1.7.3 block engine (MCB1.7.3/Core_rails). Transcription of the b1.7.3 client code (singleplayer runs World in the client;
   there is no server jar). Refs [Class:lines] are lines of ai/Other_MC_version/src_b173/net/minecraft/src (MCP names, decompiled).
   Beta facts that differ from 1.8: block ids + 4-bit metadata (no IBlockState); world height 128; NO block-event queue (playNoteAt calls
   Block.playBlock at once, so a piston moves inside onNeighborBlockChange); pistons push by raw setBlockAndMetadata (no neighbour update)
   and the TileEntityPiston finishes later; neighbour notifications recursive W E D U N S [World:423-430]; scheduled ticks cap 1000,
   (time, id) order [World:1854-1882, NextTickListEntry:39-49]; per tick the client runs updateEntities() BEFORE tick() [Minecraft:1136-1141];
   Chunk.setBlockID keeps the old metadata while onBlockRemoval runs [Chunk:270-303]; sponge removal notifies 5x5x5 cells [BlockSponge:23-34].
   Box: BX x BY x BZ cells (x fastest, then z, then y) at origin (ox, oy, oz); writes keep MG cells to the box faces (else 254). Blocks outside
   y in [0, 127] read as air and cannot be set [World:224-231, 281-296]. */
#ifndef BENGINE_H
#define BENGINE_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <math.h>

/* directions as PistonBlockTextures / Block side numbers: 0 D, 1 U, 2 N (z-1), 3 S (z+1), 4 W (x-1), 5 E (x+1) [PistonBlockTextures:5-8] */
static const int PX[6] = {0, 0, 0, 0, -1, 1}, PY[6] = {-1, 1, 0, 0, 0, 0}, PZ[6] = {0, 0, -1, 1, 0, 0}, PO[6] = {1, 0, 3, 2, 5, 4};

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
#define WH 128                       /* world height [World:224-231] */

/* block ids [Block:24-382] */
enum { B_AIR = 0, B_STONE = 1, B_SPONGE = 19, B_GLASS = 20, B_PRAIL = 27, B_DRAIL = 28, B_STICKY = 29, B_PISTON = 33, B_HEAD = 34, B_MOVING = 36,
       B_DSLAB = 43, B_SLAB = 44, B_STAIRS = 53, B_RAIL = 66, B_LEVER = 69, B_FENCE = 85, B_SOULSAND = 88, B_GLOW = 89, B_TRAP = 96 };
static const int SUPPORTED[] = {0, 1, 19, 20, 27, 28, 29, 33, 34, 36, 43, 44, 53, 66, 69, 85, 88, 89, 96};
static const char *BNAME(int id) {
  switch (id) {
    case 0: return "air"; case 1: return "stone"; case 19: return "sponge"; case 20: return "glass"; case 27: return "powered_rail";
    case 28: return "detector_rail"; case 29: return "sticky_piston"; case 33: return "piston"; case 34: return "piston_head";
    case 36: return "piston_extension"; case 43: return "double_stone_slab"; case 44: return "stone_slab"; case 53: return "wooden_stairs";
    case 66: return "rail"; case 69: return "lever"; case 85: return "fence"; case 88: return "soul_sand"; case 89: return "glowstone";
    case 96: return "trapdoor"; default: return "?";
  }
}
/* @ref Java: [Block:24-382] (no Lean model: linked directly) */
static int blockIdOf(const char *n) { for (unsigned i = 0; i < sizeof SUPPORTED / sizeof *SUPPORTED; i++) if (!strcmp(BNAME(SUPPORTED[i]), n)) return SUPPORTED[i]; return -1; }

/* block flags */
/* @ref Java: [BlockRail:13-15] (no Lean model: linked directly) */
static inline int isRailId(int id) { return id == B_RAIL || id == B_PRAIL || id == B_DRAIL; }       /* BlockRail.isRailBlock [BlockRail:13-15] */
/* @ref C-only [H]: id is Block.pistonBase (33) or Block.pistonStickyBase (29) */
static inline int isPistonBase(int id) { return id == B_PISTON || id == B_STICKY; }
/* @ref Java: [World:1550-1553] (no Lean model: linked directly) */
static inline int isNormalId(int id) { return id == B_STONE || id == B_SPONGE || id == B_DSLAB || id == B_SOULSAND || id == B_GLOW; }
/* @ref Java: [Block:779-781] (no Lean model: linked directly) */
static inline int canProvidePowerId(int id) { return id == B_LEVER || id == B_DRAIL; }
/* @ref Java: [Block:830-832] [Material:95-97] [BlockRail:255-257] (no Lean model: linked directly) */
static inline int mobilityId(int id) {
  if (id == B_HEAD || id == B_MOVING || isPistonBase(id)) return 2;           /* Material.field_31067_B = immovable [Material:31] */
  if (id == B_LEVER) return 1;                                                 /* Material.circuits: no push mobility [Material:18] */
  return 0;
}

#define MAXTK 8192
#ifndef MAXTE
#define MAXTE 65536
#endif
#define MAXLIST 16384
#ifndef MAXDEPTH
#define MAXDEPTH 1500        /* nested updates deeper -> 253 (Java would overflow its stack) */
#endif
#ifndef MAXENT
#define MAXENT 128
#endif
typedef struct { uint8_t id, meta; int32_t te; } Cell;
/* TileEntityPiston [TileEntityPiston:6-14] */
typedef struct { int x, y, z; int sid, smeta, facing; uint8_t ext, head, invalid, hasWorld; float progress, last; } TE;
/* NextTickListEntry [NextTickListEntry:3-17] */
typedef struct { int x, y, z, id; int64_t time, seq; } NTE;
typedef struct { double lo[3], hi[3]; } AABB;
/* EntityMinecart fields that matter [EntityMinecart:6-35, Entity:6-73]; kept in World.loadedEntityList order */
typedef struct {
  uint8_t type, dead, onGround, added, colH;   /* type 0..2 = EntityMinecart.minecartType, 3 = EntityBoat; colH = isCollidedHorizontally */
  double p[3], prev[3], m[3]; AABB bb; float fallDistance, width, height, yOffset;
  int32_t cc[3]; int64_t seq;       /* chunk coords (x, section 0..7, z) and order inside the chunk lists */
  int32_t fuel; double pushX, pushZ; int64_t rnd;    /* java.util.Random state of Entity.rand */
  float yaw, prevYaw; uint8_t flip;  /* rotationYaw, prevRotationYaw [Entity:23-25], field_856_i [EntityMinecart:10] */
} Ent;
typedef struct {
  Cell cell[NCELL]; uint8_t touched[NCELL]; int32_t tlist[NCELL]; int ntl;
  int32_t ox, oy, oz;
  int64_t time;                                  /* worldInfo.getWorldTime() */
  NTE tk[MAXTK]; int ntk; int64_t tickSeq;       /* scheduledTickSet / TreeSet (same content), NextTickListEntry.nextTickEntryID */
  TE tes[MAXTE]; int ntes;
  int32_t loaded[MAXLIST]; int nloaded;          /* World.loadedTileEntityList */
  int32_t pending[MAXLIST]; int npending;        /* World.field_30900_E */
  int processing;                                /* World.field_31055_L */
  uint8_t pushing[256];                          /* BlockPistonBase.field_31048_b (per Block instance) */
  int depth;
  Ent ents[MAXENT]; int nent; int64_t entSeq;
  jmp_buf jb;
} St;
static const char *OOSWHY = "";
#define OOSW(s, why) (OOSWHY = (why), longjmp((s)->jb, 253))
#define OVF(s) longjmp((s)->jb, 254)

/* ------------------------------------------------------------------ cells */
/* @ref C-only [H]: box index of a cell (-1 outside the fixed box) */
static inline long cidx(St *s, int x, int y, int z) {
  long a = (long)x - s->ox, b = (long)y - s->oy, c = (long)z - s->oz;
  if (a < 0 || a >= BX || b < 0 || b >= BY || c < 0 || c >= BZ) return -1;
  return (b * BZ + c) * BX + a;
}
/* @ref C-only [H]: true for cells at least MG away from the box faces (writes outside the inner box abort with 254) */
static inline int innerIdx(long i) {
  int x = (int)(i % BX), z = (int)((i / BX) % BZ), y = (int)(i / ((long)BX * BZ));
  return x >= MG && x < BX - MG && z >= MG && z < BZ - MG && y >= MG && y < BY - MG;
}
/* @ref C-only [H]: write access to a cell, remembering touched cells for resetSt; box overflow -> 254 */
static inline Cell *cmut(St *s, int x, int y, int z) {
  long i = cidx(s, x, y, z); if (i < 0) OVF(s);
  if (!s->touched[i]) { if (!innerIdx(i)) OVF(s); s->touched[i] = 1; s->tlist[s->ntl++] = (int32_t)i; }
  return &s->cell[i];
}
/* @ref Java: [World:224-231] (no Lean model: linked directly) */
static inline int getId(St *s, int x, int y, int z) { if (y < 0 || y >= WH) return 0; long i = cidx(s, x, y, z); return i < 0 ? 0 : s->cell[i].id; }
/* @ref Java: [World:322-339] (no Lean model: linked directly) */
static inline int getMeta(St *s, int x, int y, int z) { if (y < 0 || y >= WH) return 0; long i = cidx(s, x, y, z); return i < 0 ? 0 : s->cell[i].meta; }
/* @ref C-only [H]: tile-entity slot of a cell (Chunk.chunkTileEntityMap entry), -1 if none */
static inline int teAt(St *s, int x, int y, int z) { long i = cidx(s, x, y, z); return i < 0 ? -1 : s->cell[i].te; }

/* ------------------------------------------------------------------ forward declarations */
static int setBlockAndMetadata(St *s, int x, int y, int z, int id, int meta);
static int setBlock(St *s, int x, int y, int z, int id);
static void notifyNeighbors(St *s, int x, int y, int z, int id);
static void scheduleBlockUpdate(St *s, int x, int y, int z, int id, int delay);
static int getTileEntity(St *s, int x, int y, int z);
static void removeTileEntity(St *s, int x, int y, int z);
static void setTileEntity(St *s, int x, int y, int z, int te);
static void blockOnNeighborChange(St *s, int id, int x, int y, int z, int nid);
static void blockOnAdded(St *s, int id, int x, int y, int z);
static void blockOnRemoval(St *s, int id, int x, int y, int z);
static void blockPlay(St *s, int id, int x, int y, int z, int a, int b);
static void blockUpdateTick(St *s, int id, int x, int y, int z);
static int entityCount(St *s);
static void entUpdatePhase(St *s);
static void pistonTEPushEntities(St *s, int te, float v1, float v2);
static void detectorCollide(St *s, int x, int y, int z);
static int detectorHasCart(St *s, int x, int y, int z);
/* @ref C-only [H]: nesting depth of block updates; deeper than MAXDEPTH -> out of scope 253 (Java would overflow its stack) */
static inline void enter(St *s) { if (++s->depth > MAXDEPTH) OOSW(s, "update depth"); }
/* @ref C-only [H]: leaves one nesting level */
static inline void leave(St *s) { s->depth--; }

/* ------------------------------------------------------------------ World.set* [World:281-388], Chunk.setBlockID* [Chunk:231-303] */
/* @ref Java: [World:281-296] [Chunk:231-267] (no Lean model: linked directly) */
static int setBlockAndMetadata(St *s, int x, int y, int z, int id, int meta) {
  if (y < 0 || y >= WH) return 0;
  Cell *c = cmut(s, x, y, z);
  int old = c->id;
  if (old == id && c->meta == meta) return 0;                    /* [Chunk:235-237] */
  c->id = (uint8_t)id;
  if (old != 0) blockOnRemoval(s, old, x, y, z);                  /* sees the NEW id but the OLD metadata [Chunk:241-244] */
  cmut(s, x, y, z)->meta = (uint8_t)meta;                         /* [Chunk:246] */
  if (id != 0) blockOnAdded(s, id, x, y, z);                      /* [Chunk:262-264]; (metadata is written again at [261]) */
  return 1;
}
/* @ref Java: [World:298-314] [Chunk:270-303] (no Lean model: linked directly) */
static int setBlock(St *s, int x, int y, int z, int id) {
  if (y < 0 || y >= WH) return 0;
  Cell *c = cmut(s, x, y, z);
  int old = c->id;
  if (old == id) return 0;
  c->id = (uint8_t)id;
  if (old != 0) blockOnRemoval(s, old, x, y, z);                  /* old metadata still in place [Chunk:281-283] */
  cmut(s, x, y, z)->meta = 0;                                     /* [Chunk:285] */
  if (id != 0) blockOnAdded(s, id, x, y, z);                      /* [Chunk:297-299] */
  return 1;
}
/* @ref Java: [World:352-370] (no Lean model: linked directly) */
static int setBlockMetadata(St *s, int x, int y, int z, int m) {
  if (y < 0 || y >= WH) return 0;
  cmut(s, x, y, z)->meta = (uint8_t)m; return 1;
}
/* @ref Java: [World:423-439] (no Lean model: linked directly) */
static void notifyNeighbors(St *s, int x, int y, int z, int id) {
  static const int o[6][3] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
  for (int i = 0; i < 6; i++) {
    int nid = getId(s, x + o[i][0], y + o[i][1], z + o[i][2]);
    if (nid != 0) blockOnNeighborChange(s, nid, x + o[i][0], y + o[i][1], z + o[i][2], id);
  }
}
/* @ref Java: [World:372-379] (no Lean model: linked directly) */
static int setBlockWithNotify(St *s, int x, int y, int z, int id) {
  if (setBlock(s, x, y, z, id)) { notifyNeighbors(s, x, y, z, id); return 1; } return 0;
}
/* @ref Java: [World:381-388] (no Lean model: linked directly) */
static int setBlockAndMetadataWithNotify(St *s, int x, int y, int z, int id, int meta) {
  if (setBlockAndMetadata(s, x, y, z, id, meta)) { notifyNeighbors(s, x, y, z, id); return 1; } return 0;
}
/* @ref Java: [World:341-350] (no Lean model: linked directly) */
static void setBlockMetadataWithNotify(St *s, int x, int y, int z, int m) {
  if (setBlockMetadata(s, x, y, z, m)) notifyNeighbors(s, x, y, z, getId(s, x, y, z));
}
/* @ref Java: [World:1550-1553] (no Lean model: linked directly) */
static inline int isNormalCube(St *s, int x, int y, int z) { return isNormalId(getId(s, x, y, z)); }

/* ------------------------------------------------------------------ redstone power [World:2034-2075] */
static int isPoweringTo(St *s, int id, int x, int y, int z, int dir);          /* Block.isPoweringTo (IBlockAccess) */
static int isIndirectlyPoweringTo(St *s, int id, int x, int y, int z, int dir);
/* @ref Java: [World:2034-2037] (no Lean model: linked directly) */
static int isBlockProvidingPowerTo(St *s, int x, int y, int z, int d) { int id = getId(s, x, y, z); return id == 0 ? 0 : isIndirectlyPoweringTo(s, id, x, y, z, d); }
/* @ref Java: [World:2039-2051] (no Lean model: linked directly) */
static int isBlockGettingPowered(St *s, int x, int y, int z) {
  return isBlockProvidingPowerTo(s, x, y - 1, z, 0) || isBlockProvidingPowerTo(s, x, y + 1, z, 1) || isBlockProvidingPowerTo(s, x, y, z - 1, 2) ||
         isBlockProvidingPowerTo(s, x, y, z + 1, 3) || isBlockProvidingPowerTo(s, x - 1, y, z, 4) || isBlockProvidingPowerTo(s, x + 1, y, z, 5);
}
/* @ref Java: [World:2053-2060] (no Lean model: linked directly) */
static int isBlockIndirectlyProvidingPowerTo(St *s, int x, int y, int z, int d) {
  if (isNormalCube(s, x, y, z)) return isBlockGettingPowered(s, x, y, z);
  int id = getId(s, x, y, z); return id == 0 ? 0 : isPoweringTo(s, id, x, y, z, d);
}
/* @ref Java: [World:2062-2074] (no Lean model: linked directly) */
static int isBlockIndirectlyGettingPowered(St *s, int x, int y, int z) {
  return isBlockIndirectlyProvidingPowerTo(s, x, y - 1, z, 0) || isBlockIndirectlyProvidingPowerTo(s, x, y + 1, z, 1) ||
         isBlockIndirectlyProvidingPowerTo(s, x, y, z - 1, 2) || isBlockIndirectlyProvidingPowerTo(s, x, y, z + 1, 3) ||
         isBlockIndirectlyProvidingPowerTo(s, x - 1, y, z, 4) || isBlockIndirectlyProvidingPowerTo(s, x + 1, y, z, 5);
}
/* @ref Java: [BlockLever:208-210] [BlockDetectorRail:43-45] (no Lean model: linked directly) */
static int isPoweringTo(St *s, int id, int x, int y, int z, int dir) {
  (void)dir;
  if (id == B_LEVER || id == B_DRAIL) return (getMeta(s, x, y, z) & 8) != 0;
  return 0;
}
/* @ref Java: [BlockLever:213-231] [BlockDetectorRail:48-50] (no Lean model: linked directly) */
static int isIndirectlyPoweringTo(St *s, int id, int x, int y, int z, int dir) {
  int m = getMeta(s, x, y, z);
  if (id == B_DRAIL) return (m & 8) == 0 ? 0 : dir == 1;
  if (id == B_LEVER) {
    if ((m & 8) == 0) return 0;
    int v = m & 7;
    return (v == 6 && dir == 1) || (v == 5 && dir == 1) || (v == 4 && dir == 2) || (v == 3 && dir == 3) || (v == 2 && dir == 4) || (v == 1 && dir == 5);
  }
  return 0;
}

/* ------------------------------------------------------------------ tile entities [World:1505-1542, 1094-1184, Chunk:395-449] */
/* @ref C-only [H]: allocates a TileEntityPiston [TileEntityPiston:19-25] */
static int newPistonTE(St *s, int sid, int smeta, int facing, int ext, int head) {
  if (s->ntes >= MAXTE) OVF(s);
  TE *t = &s->tes[s->ntes]; memset(t, 0, sizeof *t); t->sid = sid; t->smeta = smeta; t->facing = facing; t->ext = (uint8_t)ext; t->head = (uint8_t)head;
  return s->ntes++;
}
/* @ref C-only [H]: append to a fixed-capacity list (overflow -> 254) */
static void listAdd(St *s, int32_t *l, int *n, int v) { if (*n >= MAXLIST) OVF(s); l[(*n)++] = v; }
/* @ref C-only [H]: ArrayList.remove(Object) on a list of tile-entity slots */
static int listRemove(int32_t *l, int *n, int v) { for (int i = 0; i < *n; i++) if (l[i] == v) { memmove(l + i, l + i + 1, (size_t)(*n - i - 1) * sizeof *l); (*n)--; return 1; } return 0; }
/* @ref C-only [H]: ArrayList.contains on a list of tile-entity slots */
static int listHas(const int32_t *l, int n, int v) { for (int i = 0; i < n; i++) if (l[i] == v) return 1; return 0; }
/* TE access outside y 0..127 would be an array index error in Java: out of scope */
/* @ref C-only [H]: tile-entity access with y outside 0..127 would be an array index error in Java: out of scope 253 */
static inline void teRange(St *s, int y) { if (y < 0 || y >= WH) OOSW(s, "tile entity access outside y 0..127"); }
/* @ref Java: [Chunk:395-415] [World:1505-1508] (no Lean model: linked directly) */
static int getTileEntity(St *s, int x, int y, int z) {
  teRange(s, y);
  Cell *c = cmut(s, x, y, z);
  int id = c->te;
  if (id < 0) return -1;                      /* isBlockContainer[id] -> BlockContainer.onBlockAdded: BlockPistonMoving.onBlockAdded is empty, TE stays null [BlockPistonMoving:16-18] */
  if (s->tes[id].invalid) { c->te = -1; return -1; }
  return id;
}
/* @ref Java: [Chunk:427-439] (no Lean model: linked directly) */
static void chunkSetTE(St *s, int x, int y, int z, int id) {
  TE *t = &s->tes[id]; t->hasWorld = 1; t->x = x; t->y = y; t->z = z;
  if (getId(s, x, y, z) == B_MOVING) { t->invalid = 0; cmut(s, x, y, z)->te = id; }   /* validate [TileEntity:95-97], put (replaces any old TE without invalidating it) */
}
/* @ref Java: [Chunk:441-449] (no Lean model: linked directly) */
static void chunkRemoveTE(St *s, int x, int y, int z) {
  Cell *c = cmut(s, x, y, z); int old = c->te;
  if (old >= 0) { c->te = -1; s->tes[old].invalid = 1; }
}
/* @ref Java: [World:1510-1525] (no Lean model: linked directly) */
static void setTileEntity(St *s, int x, int y, int z, int id) {
  if (s->tes[id].invalid) return;
  if (s->processing) { s->tes[id].x = x; s->tes[id].y = y; s->tes[id].z = z; listAdd(s, s->pending, &s->npending, id); }
  else { listAdd(s, s->loaded, &s->nloaded, id); chunkSetTE(s, x, y, z, id); }
}
/* @ref Java: [World:1527-1542] (no Lean model: linked directly) */
static void removeTileEntity(St *s, int x, int y, int z) {
  int id = getTileEntity(s, x, y, z);
  if (id >= 0 && s->processing) s->tes[id].invalid = 1;
  else { if (id >= 0) listRemove(s->loaded, &s->nloaded, id); chunkRemoveTE(s, x, y, z); }
}

/* ------------------------------------------------------------------ scheduled ticks [World:1070-1092, 1854-1882] */
/* @ref Java: [World:1070-1092] (no Lean model: linked directly) */
static void scheduleBlockUpdate(St *s, int x, int y, int z, int id, int delay) {
  int64_t seq = s->tickSeq++;                                      /* the NextTickListEntry is constructed first [NextTickListEntry:12-17] */
  int64_t t = 0; if (id > 0) t = delay + s->time;
  for (int i = 0; i < s->ntk; i++) if (s->tk[i].x == x && s->tk[i].y == y && s->tk[i].z == z && s->tk[i].id == id) return;
  if (s->ntk >= MAXTK) OVF(s);
  NTE e = {x, y, z, id, t, seq}; s->tk[s->ntk++] = e;
}
/* @ref Java: [NextTickListEntry:39-49] (no Lean model: linked directly) */
static inline int nteLess(const NTE *a, const NTE *b) { return a->time != b->time ? a->time < b->time : a->seq < b->seq; }
/* @ref Java: [World:1854-1882] (no Lean model: linked directly) */
static void tickUpdates(St *s) {
  int n = s->ntk; if (n > 1000) n = 1000;
  for (int j = 0; j < n; j++) {
    int f = 0; for (int i = 1; i < s->ntk; i++) if (nteLess(&s->tk[i], &s->tk[f])) f = i;
    NTE e = s->tk[f];
    if (e.time > s->time) break;
    s->tk[f] = s->tk[--s->ntk];
    int id = getId(s, e.x, e.y, e.z);
    if (id == e.id && id > 0) blockUpdateTick(s, id, e.x, e.y, e.z);
  }
}

/* ------------------------------------------------------------------ collision boxes (blocks) */
#define MAXBOX 512
typedef struct { AABB b[MAXBOX]; int n; } BoxList;
/* @ref C-only [H]: append to a fixed-capacity collision box list (overflow -> 254) */
static void addBox(St *s, BoxList *l, AABB b) { if (l->n >= MAXBOX) OVF(s); l->b[l->n++] = b; }
/* @ref C-only [H]: AABB constructor (no sorting, like AxisAlignedBB.getBoundingBox) */
static inline AABB bbMk(double a, double b, double c, double d, double e, double f) { AABB r = {{a, b, c}, {d, e, f}}; return r; }
/* @ref Java: [AxisAlignedBB:182-188] (no Lean model: linked directly) */
static inline int bbHits(const AABB *a, const AABB *b) {   /* a.intersectsWith(b) [AxisAlignedBB:182-188] */
  return !(b->hi[0] <= a->lo[0] || b->lo[0] >= a->hi[0]) && !(b->hi[1] <= a->lo[1] || b->lo[1] >= a->hi[1]) && !(b->hi[2] <= a->lo[2] || b->lo[2] >= a->hi[2]);
}
/* @ref C-only [H]: AABB copy shifted by a vector (unused helper) */
static inline AABB bbOffsetCopy(AABB b, double x, double y, double z) { return bbMk(b.lo[0] + x, b.lo[1] + y, b.lo[2] + z, b.hi[0] + x, b.hi[1] + y, b.hi[2] + z); }
/* Block.getCollisionBoundingBoxFromPool for a block with bounds (float constants, exact binary fractions) at (x,y,z) */
/* @ref Java: [Block:536-538] (no Lean model: linked directly) */
static inline AABB boundsBox(int x, int y, int z, double a, double b, double c, double d, double e, double f) {
  return bbMk(x + a, y + b, z + c, x + d, y + e, z + f);
}
/* trapdoor bounds from metadata [BlockTrapDoor:54-74] (floats) */
/* @ref Java: [BlockTrapDoor:44-74] (no Lean model: linked directly) */
static void trapBounds(int m, double *o) {
  float v = 0.1875f; o[0] = 0.0; o[1] = 0.0; o[2] = 0.0; o[3] = 1.0; o[4] = (double)v; o[5] = 1.0;
  if (m & 4) {
    if ((m & 3) == 0) { o[0] = 0.0; o[1] = 0.0; o[2] = (double)(1.0f - v); o[3] = 1.0; o[4] = 1.0; o[5] = 1.0; }
    if ((m & 3) == 1) { o[0] = 0.0; o[1] = 0.0; o[2] = 0.0; o[3] = 1.0; o[4] = 1.0; o[5] = (double)v; }
    if ((m & 3) == 2) { o[0] = (double)(1.0f - v); o[1] = 0.0; o[2] = 0.0; o[3] = 1.0; o[4] = 1.0; o[5] = 1.0; }
    if ((m & 3) == 3) { o[0] = 0.0; o[1] = 0.0; o[2] = 0.0; o[3] = (double)v; o[4] = 1.0; o[5] = 1.0; }
  }
}
/* getCollisionBoundingBoxFromPool(world, x, y, z) of block `id`; `meta` = metadata read from the world cell (BlockTrapDoor reads it).
   Returns 0 for null. Block bounds are never left modified in this model (every mutator resets them) [BlockStairs:49-74, BlockPistonExtension:86-127]. */
/* @ref Java: [Block:536-538] [BlockFence:19-21] [BlockSoulSand:11-13] [BlockStep:12-14] [BlockTrapDoor:44-74] (no Lean model: linked directly) */
static int collisionBoxPool(int id, int meta, int x, int y, int z, AABB *o) {
  switch (id) {
    case B_STONE: case B_SPONGE: case B_GLASS: case B_GLOW: case B_DSLAB: case B_PISTON: case B_STICKY: case B_HEAD: case B_STAIRS:
      *o = boundsBox(x, y, z, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0); return 1;
    case B_SLAB: *o = boundsBox(x, y, z, 0.0, 0.0, 0.0, 1.0, 0.5, 1.0); return 1;                     /* BlockStep ctor [BlockStep:12-14] */
    case B_FENCE: *o = bbMk((double)x, (double)y, (double)z, (double)(x + 1), (double)((float)y + 1.5f), (double)(z + 1)); return 1;   /* [BlockFence:19-21] */
    case B_SOULSAND: *o = bbMk((double)x, (double)y, (double)z, (double)(x + 1), (double)((float)(y + 1) - 0.125f), (double)(z + 1)); return 1;   /* [BlockSoulSand:11-13] */
    case B_TRAP: { double b[6]; trapBounds(meta, b); *o = boundsBox(x, y, z, b[0], b[1], b[2], b[3], b[4], b[5]); return 1; }
    default: return 0;                                                                                  /* air, rails, lever: null; moving: handled by caller */
  }
}
/* BlockPistonMoving.func_31035_a [BlockPistonMoving:130-147]: stored block's box shifted back by progress */
/* @ref Java: [BlockPistonMoving:130-147] (no Lean model: linked directly) */
static int pistonMovingBox(St *s, int sid, int x, int y, int z, float prog, int dir, AABB *o) {
  if (sid == 0 || sid == B_MOVING) return 0;
  if (!collisionBoxPool(sid, getMeta(s, x, y, z), x, y, z, o)) return 0;
  o->lo[0] = o->lo[0] - (double)((float)PX[dir] * prog); o->hi[0] = o->hi[0] - (double)((float)PX[dir] * prog);
  o->lo[1] = o->lo[1] - (double)((float)PY[dir] * prog); o->hi[1] = o->hi[1] - (double)((float)PY[dir] * prog);
  o->lo[2] = o->lo[2] - (double)((float)PZ[dir] * prog); o->hi[2] = o->hi[2] - (double)((float)PZ[dir] * prog);
  return 1;
}
/* Block.getCollidingBoundingBoxes(world, x, y, z, query, list) with the overrides of stairs [BlockStairs:49-74] and piston extension
   [BlockPistonExtension:86-127]; BlockPistonBase [BlockPistonBase:237-241] resets to a full cube */
/* @ref Java: [Block:528-533] [BlockStairs:49-74] [BlockPistonExtension:86-127] [BlockPistonBase:237-241] [BlockPistonMoving:91-103] (no Lean model: linked directly) */
static void blockColliding(St *s, int id, int x, int y, int z, const AABB *q, BoxList *l) {
  AABB b;
  if (id == B_STAIRS) {                                                        /* two boxes per metadata, each tested against the query */
    static const double T[4][2][6] = {
      {{0, 0, 0, 0.5, 0.5, 1}, {0.5, 0, 0, 1, 1, 1}}, {{0, 0, 0, 0.5, 1, 1}, {0.5, 0, 0, 1, 0.5, 1}},
      {{0, 0, 0, 1, 0.5, 0.5}, {0, 0, 0.5, 1, 1, 1}}, {{0, 0, 0, 1, 1, 0.5}, {0, 0, 0.5, 1, 0.5, 1}}};
    int m = getMeta(s, x, y, z); if (m > 3) return;
    for (int k = 0; k < 2; k++) { const double *t = T[m][k]; b = boundsBox(x, y, z, t[0], t[1], t[2], t[3], t[4], t[5]); if (bbHits(q, &b)) addBox(s, l, b); }
    return;
  }
  if (id == B_HEAD) {
    static const double T[6][2][6] = {
      {{0, 0, 0, 1, 0.25, 1}, {0.375, 0.25, 0.375, 0.625, 1, 0.625}}, {{0, 0.75, 0, 1, 1, 1}, {0.375, 0, 0.375, 0.625, 0.75, 0.625}},
      {{0, 0, 0, 1, 1, 0.25}, {0.25, 0.375, 0.25, 0.75, 0.625, 1}}, {{0, 0, 0.75, 1, 1, 1}, {0.25, 0.375, 0, 0.75, 0.625, 0.75}},
      {{0, 0, 0, 0.25, 1, 1}, {0.375, 0.25, 0.25, 0.625, 0.75, 1}}, {{0.75, 0, 0, 1, 1, 1}, {0, 0.375, 0.25, 0.75, 0.625, 0.75}}};
    int m = getMeta(s, x, y, z) & 7; if (m > 5) return;
    for (int k = 0; k < 2; k++) { const double *t = T[m][k]; b = boundsBox(x, y, z, t[0], t[1], t[2], t[3], t[4], t[5]); if (bbHits(q, &b)) addBox(s, l, b); }
    return;
  }
  if (id == B_MOVING) {                                                        /* [BlockPistonMoving:90-103] */
    int te = getTileEntity(s, x, y, z);
    if (te < 0) return;
    TE *t = &s->tes[te];
    float v = t->last + (t->progress - t->last) * 0.0f;                        /* func_31008_a(0.0F) [TileEntityPiston:48-54] */
    if (t->ext) v = 1.0f - v;
    if (pistonMovingBox(s, t->sid, x, y, z, v, t->facing, &b) && bbHits(q, &b)) addBox(s, l, b);
    return;
  }
  if (collisionBoxPool(id, getMeta(s, x, y, z), x, y, z, &b) && bbHits(q, &b)) addBox(s, l, b);
}

/* ------------------------------------------------------------------ pistons [BlockPistonBase:1-396] */
/* @ref Java: [BlockPistonBase:95-122] (no Lean model: linked directly) */
static int pistonShouldBePowered(St *s, int x, int y, int z, int f) {
  if (f != 0 && isBlockIndirectlyProvidingPowerTo(s, x, y - 1, z, 0)) return 1;
  if (f != 1 && isBlockIndirectlyProvidingPowerTo(s, x, y + 1, z, 1)) return 1;
  if (f != 2 && isBlockIndirectlyProvidingPowerTo(s, x, y, z - 1, 2)) return 1;
  if (f != 3 && isBlockIndirectlyProvidingPowerTo(s, x, y, z + 1, 3)) return 1;
  if (f != 5 && isBlockIndirectlyProvidingPowerTo(s, x + 1, y, z, 5)) return 1;
  if (f != 4 && isBlockIndirectlyProvidingPowerTo(s, x - 1, y, z, 4)) return 1;
  if (isBlockIndirectlyProvidingPowerTo(s, x, y, z, 0)) return 1;
  if (isBlockIndirectlyProvidingPowerTo(s, x, y + 2, z, 1)) return 1;
  if (isBlockIndirectlyProvidingPowerTo(s, x, y + 1, z - 1, 2)) return 1;
  if (isBlockIndirectlyProvidingPowerTo(s, x, y + 1, z + 1, 3)) return 1;
  if (isBlockIndirectlyProvidingPowerTo(s, x - 1, y + 1, z, 4)) return 1;
  return isBlockIndirectlyProvidingPowerTo(s, x + 1, y + 1, z, 5);
}
/* @ref Java: [BlockPistonBase:279-302] (no Lean model: linked directly) */
static int canPushBlock(St *s, int id, int x, int y, int z, int allowDestroy) {
  if (!isPistonBase(id)) {
    if (id == B_MOVING) return 0;                                  /* getHardness() == -1 [BlockPistonMoving:8] */
    if (mobilityId(id) == 2) return 0;
    if (!allowDestroy && mobilityId(id) == 1) return 0;
  } else if (getMeta(s, x, y, z) & 8) return 0;
  return getTileEntity(s, x, y, z) < 0;
}
/* @ref Java: [BlockPistonBase:304-335] (no Lean model: linked directly) */
static int pistonCanExtend(St *s, int x, int y, int z, int f) {
  int px = x + PX[f], py = y + PY[f], pz = z + PZ[f];
  for (int i = 0; i < 13; i++) {
    if (py <= 0 || py >= 127) return 0;
    int id = getId(s, px, py, pz);
    if (id != 0) {
      if (!canPushBlock(s, id, px, py, pz, 1)) return 0;
      if (mobilityId(id) != 1) {
        if (i == 12) return 0;
        px += PX[f]; py += PY[f]; pz += PZ[f]; continue;
      }
    }
    break;
  }
  return 1;
}
/* @ref Java: [BlockPistonBase:337-396] (no Lean model: linked directly) */
static int pistonDoExtend(St *s, int self, int x, int y, int z, int f) {
  int sticky = self == B_STICKY;
  int px = x + PX[f], py = y + PY[f], pz = z + PZ[f], n = 0;
  while (n < 13) {
    if (py <= 0 || py >= 127) return 0;
    int id = getId(s, px, py, pz);
    if (id == 0) break;
    if (!canPushBlock(s, id, px, py, pz, 1)) return 0;
    if (mobilityId(id) != 1) {
      if (n == 12) return 0;
      px += PX[f]; py += PY[f]; pz += PZ[f]; n++;
    } else {                                                        /* destroyable: dropBlockAsItem (ignored [H]), then removed with notify */
      setBlockWithNotify(s, px, py, pz, 0);
      break;
    }
  }
  while (px != x || py != y || pz != z) {
    int bx = px - PX[f], by = py - PY[f], bz = pz - PZ[f];
    int id = getId(s, bx, by, bz), meta = getMeta(s, bx, by, bz);
    if (id == self && bx == x && by == y && bz == z) {
      setBlockAndMetadata(s, px, py, pz, B_MOVING, f | (sticky ? 8 : 0));
      setTileEntity(s, px, py, pz, newPistonTE(s, B_HEAD, f | (sticky ? 8 : 0), f, 1, 0));
    } else {
      setBlockAndMetadata(s, px, py, pz, B_MOVING, meta);
      setTileEntity(s, px, py, pz, newPistonTE(s, id, meta, f, 1, 0));
    }
    px = bx; py = by; pz = bz;
  }
  return 1;
}
/* @ref Java: [BlockPistonBase:124-202] [World:2246-2251] (no Lean model: linked directly) */
static void pistonPlay(St *s, int self, int x, int y, int z, int a, int b) {
  s->pushing[self] = 1;
  int f = b, sticky = self == B_STICKY;
  if (a == 0) {
    if (pistonDoExtend(s, self, x, y, z, f)) setBlockMetadataWithNotify(s, x, y, z, f | 8);
  } else if (a == 1) {
    int te = getTileEntity(s, x + PX[f], y + PY[f], z + PZ[f]);
    if (te >= 0) {                                                                          /* TileEntityPiston.func_31011_l */
      TE *t = &s->tes[te];
      if (t->last < 1.0f) {
        t->last = t->progress = 1.0f; removeTileEntity(s, t->x, t->y, t->z); s->tes[te].invalid = 1;
        t = &s->tes[te];
        if (getId(s, t->x, t->y, t->z) == B_MOVING) setBlockAndMetadataWithNotify(s, t->x, t->y, t->z, t->sid, t->smeta);
      }
    }
    setBlockAndMetadata(s, x, y, z, B_MOVING, f);
    setTileEntity(s, x, y, z, newPistonTE(s, self, f, f, 0, 1));
    if (sticky) {
      int qx = x + PX[f] * 2, qy = y + PY[f] * 2, qz = z + PZ[f] * 2;
      int qid = getId(s, qx, qy, qz), qmeta = getMeta(s, qx, qy, qz), took = 0;
      if (qid == B_MOVING) {
        int t2 = getTileEntity(s, qx, qy, qz);
        if (t2 >= 0) {
          TE *t = &s->tes[t2];
          if (t->facing == f && t->ext) {
            if (t->last < 1.0f) {
              t->last = t->progress = 1.0f; removeTileEntity(s, t->x, t->y, t->z); s->tes[t2].invalid = 1;
              t = &s->tes[t2];
              if (getId(s, t->x, t->y, t->z) == B_MOVING) setBlockAndMetadataWithNotify(s, t->x, t->y, t->z, t->sid, t->smeta);
            }
            t = &s->tes[t2]; qid = t->sid; qmeta = t->smeta; took = 1;
          }
        }
      }
      if (took || qid <= 0 || !canPushBlock(s, qid, qx, qy, qz, 0) || (mobilityId(qid) != 0 && !isPistonBase(qid))) {
        if (!took) { s->pushing[self] = 0; setBlockWithNotify(s, x + PX[f], y + PY[f], z + PZ[f], 0); s->pushing[self] = 1; }
      } else {
        s->pushing[self] = 0; setBlockWithNotify(s, qx, qy, qz, 0); s->pushing[self] = 1;
        int hx = x + PX[f], hy = y + PY[f], hz = z + PZ[f];
        setBlockAndMetadata(s, hx, hy, hz, B_MOVING, qmeta);
        setTileEntity(s, hx, hy, hz, newPistonTE(s, qid, qmeta, f, 0, 0));
      }
    } else {
      s->pushing[self] = 0; setBlockWithNotify(s, x + PX[f], y + PY[f], z + PZ[f], 0); s->pushing[self] = 1;
    }
  }
  s->pushing[self] = 0;
}
/* @ref Java: [BlockPistonBase:78-93] (no Lean model: linked directly) */
static void pistonUpdateState(St *s, int self, int x, int y, int z) {
  (void)self;
  int meta = getMeta(s, x, y, z), f = meta & 7;
  int p = pistonShouldBePowered(s, x, y, z, f);
  if (meta != 7) {
    if (p && !(meta & 8)) {
      if (pistonCanExtend(s, x, y, z, f)) {
        setBlockMetadata(s, x, y, z, f | 8);
        int id = getId(s, x, y, z); if (id > 0) blockPlay(s, id, x, y, z, 0, f);            /* World.playNoteAt [World:2246-2251] */
      }
    } else if (!p && (meta & 8)) {
      setBlockMetadata(s, x, y, z, f);
      int id = getId(s, x, y, z); if (id > 0) blockPlay(s, id, x, y, z, 1, f);
    }
  }
}

/* ------------------------------------------------------------------ TileEntityPiston [TileEntityPiston:100-131] */
/* @ref Java: [TileEntityPiston:112-132] (no Lean model: linked directly) */
static void pistonTEUpdate(St *s, int id) {
  TE *t = &s->tes[id];
  t->last = t->progress;
  if (t->last >= 1.0f) {
    pistonTEPushEntities(s, id, 1.0f, 0.25f);
    t = &s->tes[id];
    removeTileEntity(s, t->x, t->y, t->z); s->tes[id].invalid = 1; t = &s->tes[id];
    if (getId(s, t->x, t->y, t->z) == B_MOVING) setBlockAndMetadataWithNotify(s, t->x, t->y, t->z, t->sid, t->smeta);
  } else {
    t->progress += 0.5f;
    if (t->progress >= 1.0f) t->progress = 1.0f;
    if (t->ext) pistonTEPushEntities(s, id, t->progress, t->progress - t->last + 0.0625f);
  }
}
/* @ref Java: [World:1094-1184] (no Lean model: linked directly) */
static void tileEntityPhase(St *s) {
  s->processing = 1;
  for (int i = 0; i < s->nloaded; ) {
    int id = s->loaded[i];
    if (!s->tes[id].invalid) {
      if (!s->tes[id].hasWorld) OOSW(s, "tile entity without world");
      pistonTEUpdate(s, id);
    }
    if (s->tes[id].invalid) {
      memmove(s->loaded + i, s->loaded + i + 1, (size_t)(s->nloaded - i - 1) * sizeof *s->loaded); s->nloaded--;
      chunkRemoveTE(s, s->tes[id].x, s->tes[id].y, s->tes[id].z);
    } else i++;
  }
  s->processing = 0;
  for (int j = 0; j < s->npending; j++) {
    int id = s->pending[j];
    if (!s->tes[id].invalid) {
      if (!listHas(s->loaded, s->nloaded, id)) listAdd(s, s->loaded, &s->nloaded, id);
      chunkSetTE(s, s->tes[id].x, s->tes[id].y, s->tes[id].z, id);
    }
  }
  s->npending = 0;
}

/* ------------------------------------------------------------------ rails: RailLogic [RailLogic:1-354] + BlockRail [BlockRail:1-258] */
typedef struct { int x, y, z, pw, n; int cx[4], cy[4], cz[4]; } RL;
/* @ref Java: [RailLogic:33-66] (no Lean model: linked directly) */
static void rlSet(RL *r, int m) {
  static const int T[10][2][3] = {{{0, 0, -1}, {0, 0, 1}}, {{-1, 0, 0}, {1, 0, 0}}, {{-1, 0, 0}, {1, 1, 0}}, {{-1, 1, 0}, {1, 0, 0}}, {{0, 1, -1}, {0, 0, 1}},
    {{0, 0, -1}, {0, 1, 1}}, {{1, 0, 0}, {0, 0, 1}}, {{-1, 0, 0}, {0, 0, 1}}, {{-1, 0, 0}, {0, 0, -1}}, {{1, 0, 0}, {0, 0, -1}}};
  r->n = 0;
  if (m < 0 || m > 9) return;
  for (int k = 0; k < 2; k++) { r->cx[k] = r->x + T[m][k][0]; r->cy[k] = r->y + T[m][k][1]; r->cz[k] = r->z + T[m][k][2]; }
  r->n = 2;
}
/* @ref Java: [BlockRail:8-11] (no Lean model: linked directly) */
static inline int isRailAt(St *s, int x, int y, int z) { return isRailId(getId(s, x, y, z)); }
/* @ref Java: [RailLogic:14-31] (no Lean model: linked directly) */
static void rlInit(St *s, RL *r, int x, int y, int z) {
  r->x = x; r->y = y; r->z = z;
  int id = getId(s, x, y, z), m = getMeta(s, x, y, z);
  if (!isRailId(id)) OOSW(s, "RailLogic on a non-rail block (NullPointerException in RailLogic.<init>)");
  if (id == B_PRAIL || id == B_DRAIL) { r->pw = 1; m &= ~8; } else r->pw = 0;      /* BlockRail.getIsPowered */
  rlSet(r, m);
}
/* @ref Java: [RailLogic:79-85] (no Lean model: linked directly) */
static int rlIsTrack(St *s, int x, int y, int z) { return isRailAt(s, x, y, z) || isRailAt(s, x, y + 1, z) || isRailAt(s, x, y - 1, z); }
/* @ref Java: [RailLogic:87-95] (no Lean model: linked directly) */
static int rlGetLogic(St *s, int x, int y, int z, RL *o) {
  if (isRailAt(s, x, y, z)) { rlInit(s, o, x, y, z); return 1; }
  if (isRailAt(s, x, y + 1, z)) { rlInit(s, o, x, y + 1, z); return 1; }
  if (isRailAt(s, x, y - 1, z)) { rlInit(s, o, x, y - 1, z); return 1; }
  return 0;
}
/* @ref Java: [RailLogic:97-106] (no Lean model: linked directly) */
static int rlConnectedTo(const RL *r, const RL *o) { for (int i = 0; i < r->n; i++) if (r->cx[i] == o->x && r->cz[i] == o->z) return 1; return 0; }
/* @ref Java: [RailLogic:108-117] (no Lean model: linked directly) */
static int rlInTrack(const RL *r, int x, int z) { for (int i = 0; i < r->n; i++) if (r->cx[i] == x && r->cz[i] == z) return 1; return 0; }
/* @ref Java: [RailLogic:68-77] (no Lean model: linked directly) */
static void rlPrune(St *s, RL *r) {
  for (int i = 0; i < r->n; i++) {
    RL o;
    if (rlGetLogic(s, r->cx[i], r->cy[i], r->cz[i], &o) && rlConnectedTo(&o, r)) { r->cx[i] = o.x; r->cy[i] = o.y; r->cz[i] = o.z; }
    else { for (int k = i; k + 1 < r->n; k++) { r->cx[k] = r->cx[k + 1]; r->cy[k] = r->cy[k + 1]; r->cz[k] = r->cz[k + 1]; } r->n--; i--; }
  }
}
/* @ref Java: [RailLogic:119-138] (no Lean model: linked directly) */
static int rlAdjacent(St *s, const RL *r) {
  return rlIsTrack(s, r->x, r->y, r->z - 1) + rlIsTrack(s, r->x, r->y, r->z + 1) + rlIsTrack(s, r->x - 1, r->y, r->z) + rlIsTrack(s, r->x + 1, r->y, r->z);
}
/* @ref Java: [RailLogic:140-155] (no Lean model: linked directly) */
static int rlCanConnect(const RL *r, const RL *o) {
  if (rlConnectedTo(r, o)) return 1;
  if (r->n == 2) return 0;
  return 1;
}
/* @ref Java: [RailLogic:157-220] (no Lean model: linked directly) */
static void rlConnect(St *s, RL *r, const RL *o) {
  r->cx[r->n] = o->x; r->cy[r->n] = o->y; r->cz[r->n] = o->z; r->n++;
  int f = rlInTrack(r, r->x, r->z - 1), f1 = rlInTrack(r, r->x, r->z + 1), f2 = rlInTrack(r, r->x - 1, r->z), f3 = rlInTrack(r, r->x + 1, r->z);
  int d = -1;
  if (f || f1) d = 0;
  if (f2 || f3) d = 1;
  if (!r->pw) {
    if (f1 && f3 && !f && !f2) d = 6;
    if (f1 && f2 && !f && !f3) d = 7;
    if (f && f2 && !f1 && !f3) d = 8;
    if (f && f3 && !f1 && !f2) d = 9;
  }
  if (d == 0) { if (isRailAt(s, r->x, r->y + 1, r->z - 1)) d = 4; if (isRailAt(s, r->x, r->y + 1, r->z + 1)) d = 5; }
  if (d == 1) { if (isRailAt(s, r->x + 1, r->y + 1, r->z)) d = 2; if (isRailAt(s, r->x - 1, r->y + 1, r->z)) d = 3; }
  if (d < 0) d = 0;
  int m = d;
  if (r->pw) m = (getMeta(s, r->x, r->y, r->z) & 8) | d;
  setBlockMetadataWithNotify(s, r->x, r->y, r->z, m);
}
/* @ref Java: [RailLogic:222-230] (no Lean model: linked directly) */
static int rlNeighbor(St *s, const RL *r, int x, int y, int z) {
  RL o; if (!rlGetLogic(s, x, y, z, &o)) return 0;
  rlPrune(s, &o);
  return rlCanConnect(&o, r);
}
/* @ref Java: [RailLogic:232-353] (no Lean model: linked directly) */
static void rlPlace(St *s, RL *r, int powered, int force) {
  int f = rlNeighbor(s, r, r->x, r->y, r->z - 1), f1 = rlNeighbor(s, r, r->x, r->y, r->z + 1);
  int f2 = rlNeighbor(s, r, r->x - 1, r->y, r->z), f3 = rlNeighbor(s, r, r->x + 1, r->y, r->z);
  int d = -1;
  if ((f || f1) && !f2 && !f3) d = 0;
  if ((f2 || f3) && !f && !f1) d = 1;
  if (!r->pw) {
    if (f1 && f3 && !f && !f2) d = 6;
    if (f1 && f2 && !f && !f3) d = 7;
    if (f && f2 && !f1 && !f3) d = 8;
    if (f && f3 && !f1 && !f2) d = 9;
  }
  if (d == -1) {
    if (f || f1) d = 0;
    if (f2 || f3) d = 1;
    if (!r->pw) {
      if (powered) {
        if (f1 && f3) d = 6;
        if (f2 && f1) d = 7;
        if (f3 && f) d = 9;
        if (f && f2) d = 8;
      } else {
        if (f && f2) d = 8;
        if (f3 && f) d = 9;
        if (f2 && f1) d = 7;
        if (f1 && f3) d = 6;
      }
    }
  }
  if (d == 0) { if (isRailAt(s, r->x, r->y + 1, r->z - 1)) d = 4; if (isRailAt(s, r->x, r->y + 1, r->z + 1)) d = 5; }
  if (d == 1) { if (isRailAt(s, r->x + 1, r->y + 1, r->z)) d = 2; if (isRailAt(s, r->x - 1, r->y + 1, r->z)) d = 3; }
  if (d < 0) d = 0;
  rlSet(r, d);
  int m = d;
  if (r->pw) m = (getMeta(s, r->x, r->y, r->z) & 8) | d;
  if (force || getMeta(s, r->x, r->y, r->z) != m) {
    setBlockMetadataWithNotify(s, r->x, r->y, r->z, m);
    for (int i = 0; i < r->n; i++) {
      RL o;
      if (rlGetLogic(s, r->cx[i], r->cy[i], r->cz[i], &o)) { rlPrune(s, &o); if (rlCanConnect(&o, r)) rlConnect(s, &o, r); }
    }
  }
}
/* @ref Java: [BlockRail:153-157] (no Lean model: linked directly) */
static void railUpdateShape(St *s, int x, int y, int z, int force) { RL r; rlInit(s, &r, x, y, z); rlPlace(s, &r, isBlockIndirectlyGettingPowered(s, x, y, z), force); }
static int poweredSearch(St *s, int x, int y, int z, int meta, int fwd, int dist);
/* @ref Java: [BlockRail:229-252] (no Lean model: linked directly) */
static int poweredSame(St *s, int x, int y, int z, int fwd, int dist, int dir) {
  if (getId(s, x, y, z) != B_PRAIL) return 0;
  int m = getMeta(s, x, y, z), v = m & 7;
  if (dir == 1 && (v == 0 || v == 4 || v == 5)) return 0;
  if (dir == 0 && (v == 1 || v == 2 || v == 3)) return 0;
  if (m & 8) {
    if (!isBlockIndirectlyGettingPowered(s, x, y, z) && !isBlockIndirectlyGettingPowered(s, x, y + 1, z)) return poweredSearch(s, x, y, z, m, fwd, dist + 1);
    return 1;
  }
  return 0;
}
/* @ref Java: [BlockRail:159-227] (no Lean model: linked directly) */
static int poweredSearch(St *s, int x, int y, int z, int meta, int fwd, int dist) {
  if (dist >= 8) return 0;
  int v = meta & 7, flag = 1;
  switch (v) {
    case 0: if (fwd) z++; else z--; break;
    case 1: if (fwd) x--; else x++; break;
    case 2: if (fwd) x--; else { x++; y++; flag = 0; } v = 1; break;
    case 3: if (fwd) { x--; y++; flag = 0; } else x++; v = 1; break;
    case 4: if (fwd) z++; else { z--; y++; flag = 0; } v = 0; break;
    case 5: if (fwd) { z++; y++; flag = 0; } else z--; v = 0; break;
  }
  if (poweredSame(s, x, y, z, fwd, dist, v)) return 1;
  return flag && poweredSame(s, x, y - 1, z, fwd, dist, v);
}
/* @ref Java: [BlockRail:94-150] (no Lean model: linked directly) */
static void railNeighborChange(St *s, int id, int x, int y, int z, int nid) {
  int m = getMeta(s, x, y, z), v = m;
  int ispw = id == B_PRAIL || id == B_DRAIL;
  if (ispw) v &= 7;
  int pop = 0;
  if (!isNormalCube(s, x, y - 1, z)) pop = 1;
  if (v == 2 && !isNormalCube(s, x + 1, y, z)) pop = 1;
  if (v == 3 && !isNormalCube(s, x - 1, y, z)) pop = 1;
  if (v == 4 && !isNormalCube(s, x, y, z - 1)) pop = 1;
  if (v == 5 && !isNormalCube(s, x, y, z + 1)) pop = 1;
  if (pop) { setBlockWithNotify(s, x, y, z, 0); return; }                              /* dropBlockAsItem ignored [H] */
  if (id == B_PRAIL) {
    int p = isBlockIndirectlyGettingPowered(s, x, y, z) || isBlockIndirectlyGettingPowered(s, x, y + 1, z);
    p = p || poweredSearch(s, x, y, z, m, 1, 0) || poweredSearch(s, x, y, z, m, 0, 0);
    int ch = 0;
    if (p && !(m & 8)) { setBlockMetadataWithNotify(s, x, y, z, v | 8); ch = 1; }
    else if (!p && (m & 8)) { setBlockMetadataWithNotify(s, x, y, z, v); ch = 1; }
    if (ch) {
      notifyNeighbors(s, x, y - 1, z, id);
      if (v == 2 || v == 3 || v == 4 || v == 5) notifyNeighbors(s, x, y + 1, z, id);
    }
  } else if (nid > 0 && canProvidePowerId(nid) && !ispw) {
    RL r; rlInit(s, &r, x, y, z);
    if (rlAdjacent(s, &r) == 3) railUpdateShape(s, x, y, z, 0);
  }
}
/* @ref Java: [BlockDetectorRail:52-80] (no Lean model: linked directly) */
static void detectorSet(St *s, int x, int y, int z, int meta) {
  int on = (meta & 8) != 0, has = detectorHasCart(s, x, y, z);
  if (has && !on) { setBlockMetadataWithNotify(s, x, y, z, meta | 8); notifyNeighbors(s, x, y, z, B_DRAIL); notifyNeighbors(s, x, y - 1, z, B_DRAIL); }
  if (!has && on) { setBlockMetadataWithNotify(s, x, y, z, meta & 7); notifyNeighbors(s, x, y, z, B_DRAIL); notifyNeighbors(s, x, y - 1, z, B_DRAIL); }
  if (has) scheduleBlockUpdate(s, x, y, z, B_DRAIL, 20);
}
/* @ref Java: [BlockDetectorRail:23-30] (no Lean model: linked directly) */
static void detectorCollide(St *s, int x, int y, int z) {
  int m = getMeta(s, x, y, z);
  if ((m & 8) == 0) detectorSet(s, x, y, z, m);
}

/* ------------------------------------------------------------------ other blocks */
/* BlockTrapDoor.onNeighborBlockChange [BlockTrapDoor:103-134] */
/* @ref Java: [BlockTrapDoor:103-134] [BlockTrapDoor:93-100] (no Lean model: linked directly) */
static void trapNeighborChange(St *s, int x, int y, int z, int nid) {
  int m = getMeta(s, x, y, z), ax = x, az = z;
  if ((m & 3) == 0) az++;
  if ((m & 3) == 1) az--;
  if ((m & 3) == 2) ax++;
  if ((m & 3) == 3) ax--;
  if (!isNormalCube(s, ax, y, az)) setBlockWithNotify(s, x, y, z, 0);                  /* dropBlockAsItem ignored [H] */
  if (nid > 0 && canProvidePowerId(nid)) {
    int p = isBlockIndirectlyGettingPowered(s, x, y, z);
    int mm = getMeta(s, x, y, z);                                                      /* onPoweredBlockChange re-reads the metadata [BlockTrapDoor:93-100] */
    int open = (mm & 4) > 0;
    if (open != p) setBlockMetadataWithNotify(s, x, y, z, mm ^ 4);
  }
}
/* BlockLever.canPlaceBlockAt [BlockLever:42-52] and checkIfAttachedToBlock [BlockLever:124-132] */
/* @ref Java: [BlockLever:124-132] [BlockLever:42-52] (no Lean model: linked directly) */
static int leverAttached(St *s, int x, int y, int z) {
  int ok = isNormalCube(s, x - 1, y, z) || isNormalCube(s, x + 1, y, z) || isNormalCube(s, x, y, z - 1) || isNormalCube(s, x, y, z + 1) || isNormalCube(s, x, y - 1, z);
  if (!ok) { setBlockWithNotify(s, x, y, z, 0); return 0; }                             /* drop ignored [H] */
  return 1;
}
/* @ref Java: [BlockLever:158-182] [BlockLever:186-204] (no Lean model: linked directly) */
static void leverNotifyAttached(St *s, int x, int y, int z, int v) {
  if (v == 1) notifyNeighbors(s, x - 1, y, z, B_LEVER);
  else if (v == 2) notifyNeighbors(s, x + 1, y, z, B_LEVER);
  else if (v == 3) notifyNeighbors(s, x, y, z - 1, B_LEVER);
  else if (v == 4) notifyNeighbors(s, x, y, z + 1, B_LEVER);
  else notifyNeighbors(s, x, y - 1, z, B_LEVER);
}
/* Block.blockActivated of the lever [BlockLever:158-182] (trigger `use`); trapdoor [BlockTrapDoor:82-91] */
/* @ref Java: [BlockLever:158-182] [BlockTrapDoor:82-91] (no Lean model: linked directly) */
static void blockActivate(St *s, int x, int y, int z) {
  int id = getId(s, x, y, z), m = getMeta(s, x, y, z);
  if (id == B_LEVER) {
    int v = m & 7, w = 8 - (m & 8);
    setBlockMetadataWithNotify(s, x, y, z, v + w);
    notifyNeighbors(s, x, y, z, B_LEVER);
    leverNotifyAttached(s, x, y, z, v);
  } else if (id == B_TRAP) setBlockMetadataWithNotify(s, x, y, z, m ^ 4);
}

/* ------------------------------------------------------------------ block dispatch */
/* @ref Java: [Block:561-562] (no Lean model: linked directly) */
static void blockOnNeighborChange(St *s, int id, int x, int y, int z, int nid) {
  enter(s);
  switch (id) {
    case B_PISTON: case B_STICKY: if (!s->pushing[id]) pistonUpdateState(s, id, x, y, z); break;         /* [BlockPistonBase:65-70] */
    case B_HEAD: {                                                                                        /* [BlockPistonExtension:154-171] */
      int d = getMeta(s, x, y, z) & 7, b = getId(s, x - PX[d], y - PY[d], z - PZ[d]);
      if (!isPistonBase(b)) setBlockWithNotify(s, x, y, z, 0);
      else blockOnNeighborChange(s, b, x - PX[d], y - PY[d], z - PZ[d], nid);
      break; }
    case B_MOVING: (void)getTileEntity(s, x, y, z); break;                                                /* [BlockPistonMoving:80-84] */
    case B_RAIL: case B_PRAIL: case B_DRAIL: railNeighborChange(s, id, x, y, z, nid); break;
    case B_TRAP: trapNeighborChange(s, x, y, z, nid); break;
    case B_LEVER:                                                                                         /* [BlockLever:89-122] */
      if (leverAttached(s, x, y, z)) {
        int v = getMeta(s, x, y, z) & 7, pop = 0;
        if (!isNormalCube(s, x - 1, y, z) && v == 1) pop = 1;
        if (!isNormalCube(s, x + 1, y, z) && v == 2) pop = 1;
        if (!isNormalCube(s, x, y, z - 1) && v == 3) pop = 1;
        if (!isNormalCube(s, x, y, z + 1) && v == 4) pop = 1;
        if (!isNormalCube(s, x, y - 1, z) && v == 5) pop = 1;
        if (!isNormalCube(s, x, y - 1, z) && v == 6) pop = 1;
        if (pop) setBlockWithNotify(s, x, y, z, 0);
      }
      break;
    default: break;
  }
  leave(s);
}
/* @ref Java: [Block:568-569] (no Lean model: linked directly) */
static void blockOnAdded(St *s, int id, int x, int y, int z) {
  enter(s);
  switch (id) {
    case B_PISTON: case B_STICKY: if (getTileEntity(s, x, y, z) < 0) pistonUpdateState(s, id, x, y, z); break;   /* [BlockPistonBase:72-76] */
    case B_RAIL: case B_PRAIL: case B_DRAIL: railUpdateShape(s, x, y, z, 1); break;                              /* [BlockRail:87-91] */
    case B_SLAB: case B_DSLAB: {                                                                                 /* [BlockStep:49-63] */
      int below = getId(s, x, y - 1, z), m = getMeta(s, x, y, z), mb = getMeta(s, x, y - 1, z);
      if (m == mb && below == B_SLAB) { setBlockWithNotify(s, x, y, z, 0); setBlockAndMetadataWithNotify(s, x, y - 1, z, B_DSLAB, m); }
      break; }
    default: break;
  }
  leave(s);
}
/* @ref Java: [Block:571-572] (no Lean model: linked directly) */
static void blockOnRemoval(St *s, int id, int x, int y, int z) {
  enter(s);
  switch (id) {
    case B_HEAD: {                                                                                                /* [BlockPistonExtension:24-38] */
      int m = getMeta(s, x, y, z), d = PO[m & 7];
      int bx = x + PX[d], by = y + PY[d], bz = z + PZ[d], b = getId(s, bx, by, bz);
      if (isPistonBase(b) && (getMeta(s, bx, by, bz) & 8)) setBlockWithNotify(s, bx, by, bz, 0);
      break; }
    case B_MOVING: {                                                                                              /* [BlockPistonMoving:20-28] */
      int te = getTileEntity(s, x, y, z);
      if (te >= 0) {                                                                                              /* TileEntityPiston.func_31011_l [TileEntityPiston:100-109] */
        TE *t = &s->tes[te];
        if (t->last < 1.0f) {
          t->last = t->progress = 1.0f; removeTileEntity(s, t->x, t->y, t->z); s->tes[te].invalid = 1; t = &s->tes[te];
          if (getId(s, t->x, t->y, t->z) == B_MOVING) setBlockAndMetadataWithNotify(s, t->x, t->y, t->z, t->sid, t->smeta);
        }
      } else removeTileEntity(s, x, y, z);                                                                        /* BlockContainer.onBlockRemoval [BlockContainer:20-23] */
      break; }
    case B_SPONGE:                                                                                                /* [BlockSponge:23-34] */
      for (int a = x - 2; a <= x + 2; a++) for (int b = y - 2; b <= y + 2; b++) for (int c = z - 2; c <= z + 2; c++) notifyNeighbors(s, a, b, c, getId(s, a, b, c));
      break;
    case B_LEVER: {                                                                                               /* [BlockLever:185-205] */
      int m = getMeta(s, x, y, z);
      if (m & 8) { notifyNeighbors(s, x, y, z, B_LEVER); leverNotifyAttached(s, x, y, z, m & 7); }
      break; }
    default: break;
  }
  leave(s);
}
/* @ref Java: [BlockPistonBase:124] (no Lean model: linked directly) */
static void blockPlay(St *s, int id, int x, int y, int z, int a, int b) { enter(s); if (isPistonBase(id)) pistonPlay(s, id, x, y, z, a, b); leave(s); }
/* @ref Java: [BlockDetectorRail:33-40] (no Lean model: linked directly) */
static void blockUpdateTick(St *s, int id, int x, int y, int z) {
  enter(s);
  if (id == B_DRAIL) { int m = getMeta(s, x, y, z); if (m & 8) detectorSet(s, x, y, z, m); }
  leave(s);
}

#include "bent.h"

/* ------------------------------------------------------------------ client tick [Minecraft:1130-1142] */
/* @ref Java: [Minecraft:1136-1141] (no Lean model: linked directly) */
static void clientTick(St *s) {
  s->depth = 0;
  entUpdatePhase(s);                         /* World.updateEntities [World:1094-1184]: entities first ... */
  tileEntityPhase(s);                        /* ... then loadedTileEntityList */
  s->time++;                                 /* World.tick: worldInfo.setWorldTime(time + 1) [World:1676-1678] */
  tickUpdates(s);                            /* TickUpdates(false) [World:1679] */
}
/* @ref C-only [H]: clears the touched cells and the world state between runs */
static void resetSt(St *s, int32_t ox, int32_t oy, int32_t oz) {
  for (int i = 0; i < s->ntl; i++) { s->cell[s->tlist[i]].id = 0; s->cell[s->tlist[i]].meta = 0; s->cell[s->tlist[i]].te = -1; s->touched[s->tlist[i]] = 0; }
  static int first = 1;
  if (first) { for (long i = 0; i < NCELL; i++) { s->cell[i].id = 0; s->cell[i].meta = 0; s->cell[i].te = -1; } first = 0; }
  s->ntl = 0; s->ox = ox; s->oy = oy; s->oz = oz; s->time = 0; s->ntk = 0; s->tickSeq = 0;
  s->ntes = s->nloaded = s->npending = 0; s->processing = 0; s->depth = 0; memset(s->pushing, 0, sizeof s->pushing);
  s->nent = 0; s->entSeq = 0;
}
#endif
