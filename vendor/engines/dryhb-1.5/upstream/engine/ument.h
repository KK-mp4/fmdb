/* ument.h: entities of MC1.5/Core_tnt, ported from MC1.8/Core_tnt and changed to follow the 1.5 server code
   (ai/Other_MC_version/src_1_5/net/minecraft/src): World.getCollidingBoundingBoxes, Entity.moveEntity (posY = box bottom + yOffset),
   doBlockCollisions, EntityFallingSand, EntityTNTPrimed, EntityMinecart + Furnace / Container / Hopper / Empty,
   TileEntityPiston.updatePushedObjects + BlockPistonMoving.getAxisAlignedBB, the entity loop and chunk entity lists.
   1.5 AABBs are never re-sorted into min <= max (a piston-moved plate box can be inside out), collision boxes are written
   out below from the Block classes, and the only Block bounds that persist between calls are the wooden slab's.
   Out of scope (code 253): a primed TNT reaching fuse <= 0 (explosion), an anvil landing with ceil(fallDistance - 1) > 0 (damage roll on
   an unseeded entity Random), a hopper minecart with >= 2 source inventories (World.rand choice).
   Random: the EntityTNTPrimed ignition angle (Math.random) is taken as 0 [H] (oracle forces the same); other draws have no state effect. */
#include "sintable.h"

/* ------------------------------------------------------------------ MathHelper [MathHelper] */
/* @ref C-only [H]: raw bits -> float */
static inline float u2f(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
/* @ref C-only [H]: raw bits -> double */
static inline double u2d(uint64_t b) { double f; memcpy(&f, &b, 8); return f; }
/* @ref Java: [MathHelper:8-10] (no Lean model: linked directly) */
static inline float mhSin(float v) { return u2f(SIN_TABLE_BITS[(int)(v * 10430.378f) & 65535]); }
/* @ref Java: [MathHelper:12-14] (no Lean model: linked directly) */
static inline float mhCos(float v) { return u2f(SIN_TABLE_BITS[(int)(v * 10430.378f + 16384.0f) & 65535]); }
/* @ref Java: [MathHelper:16-18] (no Lean model: linked directly) */
static inline float mhSqrt(double v) { return (float)sqrt(v); }
/* @ref Java: [MathHelper:29-32] (no Lean model: linked directly) */
static inline int mhFloor(double v) { int i = (int)v; return v < (double)i ? i - 1 : i; }
/* @ref Java: [MathHelper:47-50] (no Lean model: linked directly) */
static inline int mhCeilF(float v) { int i = (int)v; return v > (float)i ? i + 1 : i; }
/* @ref Java: [MathHelper:52-55] (no Lean model: linked directly) */
static inline int mhCeil(double v) { int i = (int)v; return v > (double)i ? i + 1 : i; }
/* @ref Java: [MathHelper:57-63] (no Lean model: linked directly) */
static inline double mhClamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
/* ------------------------------------------------------------------ Java Math.atan2 (fdlibm), used for the minecart yaw in 1.5 */
/* @ref C-only [H]: high 32 bits of a double (fdlibm port of Java Math.atan2) */
static inline int32_t fdHi(double d) { uint64_t b; memcpy(&b, &d, 8); return (int32_t)(b >> 32); }
/* @ref C-only [H]: low 32 bits of a double (fdlibm port) */
static inline uint32_t fdLo(double d) { uint64_t b; memcpy(&b, &d, 8); return (uint32_t)b; }
static const double ATANHI[4] = {4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01, 1.57079632679489655800e+00};
static const double ATANLO[4] = {2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17, 6.12323399573676603587e-17};
static const double AT[11] = {3.33333333333329318027e-01, -1.99999999998764832476e-01, 1.42857142725034663711e-01, -1.11111104054623557880e-01,
  9.09088713343650656196e-02, -7.69187620504482999495e-02, 6.66107313738753120669e-02, -5.83357013379057348645e-02,
  4.97687799461593236017e-02, -3.65315727442169155270e-02, 1.62858201153657823623e-02};
/* @ref C-only [H]: fdlibm atan, as used by java.lang.Math.atan2 */
static double jatan(double x) {
  int32_t hx = fdHi(x), ix = hx & 0x7fffffff, id;
  if (ix >= 0x44100000) {
    if (ix > 0x7ff00000 || (ix == 0x7ff00000 && fdLo(x) != 0)) return x + x;
    return hx > 0 ? ATANHI[3] + ATANLO[3] : -ATANHI[3] - ATANLO[3];
  }
  if (ix < 0x3fdc0000) {
    if (ix < 0x3e200000) { if (1.0e300 + x > 1.0) return x; }
    id = -1;
  } else {
    x = fabs(x);
    if (ix < 0x3ff30000) {
      if (ix < 0x3fe60000) { id = 0; x = (2.0 * x - 1.0) / (2.0 + x); }
      else { id = 1; x = (x - 1.0) / (x + 1.0); }
    } else {
      if (ix < 0x40038000) { id = 2; x = (x - 1.5) / (1.0 + 1.5 * x); }
      else { id = 3; x = -1.0 / x; }
    }
  }
  double z = x * x, w = z * z;
  double s1 = z * (AT[0] + w * (AT[2] + w * (AT[4] + w * (AT[6] + w * (AT[8] + w * AT[10])))));
  double s2 = w * (AT[1] + w * (AT[3] + w * (AT[5] + w * (AT[7] + w * AT[9]))));
  if (id < 0) return x - x * (s1 + s2);
  z = ATANHI[id] - ((x * (s1 + s2) - ATANLO[id]) - x);
  return hx < 0 ? -z : z;
}
/* @ref C-only [H]: fdlibm atan2 = java.lang.Math.atan2 (minecart yaw) */
static double jatan2(double y, double x) {
  const double tiny = 1.0e-300, pi_o_4 = 7.8539816339744827900E-01, pi_o_2 = 1.5707963267948965580E+00,
    pi = 3.1415926535897931160E+00, pi_lo = 1.2246467991473531772E-16;
  int32_t hx = fdHi(x), ix = hx & 0x7fffffff, hy = fdHi(y), iy = hy & 0x7fffffff;
  uint32_t lx = fdLo(x), ly = fdLo(y);
  if ((uint32_t)(ix | ((lx | -lx) >> 31)) > 0x7ff00000u || (uint32_t)(iy | ((ly | -ly) >> 31)) > 0x7ff00000u) return x + y;
  if (((uint32_t)(hx - 0x3ff00000) | lx) == 0) return jatan(y);
  int m = ((hy >> 31) & 1) | ((hx >> 30) & 2);
  if (((uint32_t)iy | ly) == 0) { switch (m) { case 0: case 1: return y; case 2: return pi + tiny; default: return -pi - tiny; } }
  if (((uint32_t)ix | lx) == 0) return hy < 0 ? -pi_o_2 - tiny : pi_o_2 + tiny;
  if (ix == 0x7ff00000) {
    if (iy == 0x7ff00000) { switch (m) { case 0: return pi_o_4 + tiny; case 1: return -pi_o_4 - tiny; case 2: return 3.0 * pi_o_4 + tiny; default: return -3.0 * pi_o_4 - tiny; } }
    switch (m) { case 0: return 0.0; case 1: return -0.0; case 2: return pi + tiny; default: return -pi - tiny; }
  }
  if (iy == 0x7ff00000) return hy < 0 ? -pi_o_2 - tiny : pi_o_2 + tiny;
  int32_t k = (iy - ix) >> 20;
  double z;
  if (k > 60) z = pi_o_2 + 0.5 * pi_lo;
  else if (hx < 0 && k < -60) z = 0.0;
  else z = jatan(fabs(y / x));
  switch (m) {
    case 0: return z;
    case 1: return -z;                                                       /* __HI(z) ^= 0x80000000 */
    case 2: return pi - (z - pi_lo);
    default: return (z - pi_lo) - pi;
  }
}
/* @ref Java: [MathHelper:95-106] (no Lean model: linked directly) */
static inline float wrapDeg(float v) { v = fmodf(v, 360.0f); if (v >= 180.0f) v -= 360.0f; if (v < -180.0f) v += 360.0f; return v; }

/* ------------------------------------------------------------------ AxisAlignedBB */
/* @ref Java: [AxisAlignedBB:29-37] (no Lean model: linked directly) */
static inline AABB bbMk(double x1, double y1, double z1, double x2, double y2, double z2) {
  AABB b = {{x1, y1, z1}, {x2, y2, z2}};
  return b;
}
/* @ref Java: [AxisAlignedBB:83-85] (no Lean model: linked directly) */
static inline AABB bbOff(AABB b, double x, double y, double z) { return bbMk(b.lo[0] + x, b.lo[1] + y, b.lo[2] + z, b.hi[0] + x, b.hi[1] + y, b.hi[2] + z); }
/* @ref Java: [AxisAlignedBB:39-71] (no Lean model: linked directly) */
static inline AABB bbExpand(AABB b, double x, double y, double z) {
  double d[3] = {x, y, z}, lo[3], hi[3];
  for (int a = 0; a < 3; a++) { lo[a] = b.lo[a]; hi[a] = b.hi[a]; if (d[a] < 0.0) lo[a] += d[a]; else if (d[a] > 0.0) hi[a] += d[a]; }
  return bbMk(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
}
/* @ref Java: [AxisAlignedBB:73-81] (no Lean model: linked directly) */
static inline AABB bbGrow(AABB b, double x, double y, double z) { return bbMk(b.lo[0] - x, b.lo[1] - y, b.lo[2] - z, b.hi[0] + x, b.hi[1] + y, b.hi[2] + z); }
/* @ref Java: [AxisAlignedBB:159-165] (no Lean model: linked directly) */
static inline int bbHits(const AABB *a, const AABB *b) {
  return a->lo[0] < b->hi[0] && a->hi[0] > b->lo[0] && a->lo[1] < b->hi[1] && a->hi[1] > b->lo[1] && a->lo[2] < b->hi[2] && a->hi[2] > b->lo[2];
}
/* calculateX/Y/ZOffset [AxisAlignedBB]: `this` = the obstacle box t, other = the moving box o */
/* @ref Java: [AxisAlignedBB:87-109] [AxisAlignedBB:111-133] [AxisAlignedBB:135-157] (no Lean model: linked directly) */
static double bbCalc(const AABB *t, const AABB *o, double off, int a) {
  int b = (a + 1) % 3, c = (a + 2) % 3;
  if (!(o->hi[b] > t->lo[b] && o->lo[b] < t->hi[b] && o->hi[c] > t->lo[c] && o->lo[c] < t->hi[c])) return off;
  if (off > 0.0 && o->hi[a] <= t->lo[a]) { double d = t->lo[a] - o->hi[a]; if (d < off) off = d; }
  else if (off < 0.0 && o->lo[a] >= t->hi[a]) { double d = t->hi[a] - o->lo[a]; if (d > off) off = d; }
  return off;
}

/* ------------------------------------------------------------------ block collision boxes (Block classes of 1.5) */
#define MAXBOX 512
typedef struct { AABB b[MAXBOX]; int n; } BoxList;
/* @ref C-only [H]: appends to a fixed-capacity box list (overflow -> 254) */
static void addBox(St *s, BoxList *l, AABB b) { if (l->n >= MAXBOX) OVF(s); l->b[l->n++] = b; }
/* @ref Java: [Block:608-610] (no Lean model: linked directly) */
static inline AABB bbAt(P3 c, float x0, float y0, float z0, float x1, float y1, float z1) {
  return bbMk(c.x + (double)x0, c.y + (double)y0, c.z + (double)z0, c.x + (double)x1, c.y + (double)y1, c.z + (double)z1);
}
static int getCollisionBB(St *s, Pos p, BS st, AABB *out);
/* @ref Java: [BlockPistonMoving:130-159] (no Lean model: linked directly) */
static int pistonMovingBB(St *s, Pos p, BS st, float prog, int f, AABB *out) {
  int t = TY(st);
  if (t == T_MOVING || t == T_AIR) return 0;
  AABB b;
  if (!getCollisionBB(s, p, st, &b)) return 0;
  if (DX[f] < 0) b.lo[0] -= (double)((float)DX[f] * prog); else b.hi[0] -= (double)((float)DX[f] * prog);
  if (DY[f] < 0) b.lo[1] -= (double)((float)DY[f] * prog); else b.hi[1] -= (double)((float)DY[f] * prog);
  if (DZ[f] < 0) b.lo[2] -= (double)((float)DZ[f] * prog); else b.hi[2] -= (double)((float)DZ[f] * prog);
  *out = b;
  return 1;
}
/* @ref Java: [BlockWall:81-89] (no Lean model: linked directly) */
static inline int wallAt(St *s, Pos q) { return wallConnects(s, q); }
/* getCollisionBoundingBoxFromPool of the block of `st` at p: the overrides read the metadata of the cell at p (during a
   piston move that is the moving block's metadata), not of `st`.
   @ref Java: [Block.getCollisionBoundingBoxFromPool] (no Lean model: linked directly) */
/* @ref Java: [Block:608-610] [BlockPistonMoving:91-103] [BlockPistonBase:212-215] [BlockPistonBase:173-198] [BlockFenceGate:15-24] [BlockWall:75-79] (no Lean model: linked directly) */
static int getCollisionBB(St *s, Pos p, BS st, AABB *out) {
  int t = TY(st);
  if (t == T_AIR || t == T_LEVER || isRailT(t)) return 0;
  if (t == T_MOVING) {                                                     /* [BlockPistonMoving] */
    int id = getTileEntity(s, p);
    if (id < 0 || s->tes[id].kind != TE_PISTON) return 0;
    TE *te = &s->tes[id];
    float v = te->lastProgress;                                            /* getProgress(0.0F) */
    if (te->extending) v = 1.0f - v;
    return pistonMovingBB(s, p, te->state, v, te->facing, out);
  }
  P3 c = toP3(s, p);
  if (t == T_GATE) {                                                       /* [BlockFenceGate]: float sums */
    int m = metaOf(get(s, p));
    if (m & 4) return 0;
    if (m != 2 && m != 0)
      *out = bbMk((double)((float)c.x + 0.375f), (double)c.y, (double)c.z, (double)((float)c.x + 0.625f), (double)((float)c.y + 1.5f), (double)(c.z + 1));
    else
      *out = bbMk((double)c.x, (double)c.y, (double)((float)c.z + 0.375f), (double)(c.x + 1), (double)((float)c.y + 1.5f), (double)((float)c.z + 0.625f));
    return 1;
  }
  if (t == T_WALL) {                                                       /* [BlockWall]: bounds from 4 neighbours of p, maxY = 1.5 */
    int n = wallAt(s, rel(p, D_NORTH, 1)), so = wallAt(s, rel(p, D_SOUTH, 1)), w = wallAt(s, rel(p, D_WEST, 1)), e = wallAt(s, rel(p, D_EAST, 1));
    float x0 = w ? 0.0f : 0.25f, x1 = e ? 1.0f : 0.75f, z0 = n ? 0.0f : 0.25f, z1 = so ? 1.0f : 0.75f;
    if (n && so && !w && !e) { x0 = 0.3125f; x1 = 0.6875f; }
    else if (!n && !so && w && e) { z0 = 0.3125f; z1 = 0.6875f; }
    *out = bbAt(c, x0, 0.0f, z0, x1, 1.5f, z1);
    return 1;
  }
  if (isPistonT(t)) {                                                      /* [BlockPistonBase.setBlockBoundsBasedOnState] */
    int m = metaOf(get(s, p)); float b[6] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
    if (m & 8) switch (m & 7) {
      case 0: b[1] = 0.25f; break; case 1: b[4] = 0.75f; break; case 2: b[2] = 0.25f; break;
      case 3: b[5] = 0.75f; break; case 4: b[0] = 0.25f; break; case 5: b[3] = 0.75f; break;
    }
    *out = bbAt(c, b[0], b[1], b[2], b[3], b[4], b[5]);
    return 1;
  }
  if (t == T_SLAB) { *out = bbAt(c, 0.0f, s->slabTop ? 0.5f : 0.0f, 0.0f, 1.0f, s->slabTop ? 1.0f : 0.5f, 1.0f); return 1; }   /* shared Block bounds */
  *out = bbAt(c, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);                       /* full cube (also a carried piston head and the anvil) */
  return 1;
}
/* [head plate, rod] of an extended piston head by direction [BlockPistonExtension.addCollisionBoxesToList] */
static const float HEADBOX[6][2][6] = {
  {{0, 0, 0, 1, 0.25f, 1}, {0.375f, 0.25f, 0.375f, 0.625f, 1, 0.625f}},
  {{0, 0.75f, 0, 1, 1, 1}, {0.375f, 0, 0.375f, 0.625f, 0.75f, 0.625f}},
  {{0, 0, 0, 1, 1, 0.25f}, {0.25f, 0.375f, 0.25f, 0.75f, 0.625f, 1}},
  {{0, 0, 0.75f, 1, 1, 1}, {0.25f, 0.375f, 0, 0.75f, 0.625f, 0.75f}},
  {{0, 0, 0, 0.25f, 1, 1}, {0.375f, 0.25f, 0.25f, 0.625f, 0.75f, 1}},
  {{0.75f, 0, 0, 1, 1, 1}, {0, 0.375f, 0.25f, 0.75f, 0.625f, 0.75f}}};
/* addCollisionBoxesToList of the world block at p. @ref Java: [Block.addCollisionBoxesToList] (no Lean model: linked directly) */
/* @ref Java: [Block:601-606] [BlockPistonExtension:63-104] [BlockHalfSlab:45-48] [BlockHalfSlab:22-33] (no Lean model: linked directly) */
static void stateBoxes(St *s, Pos p, BS st, const AABB *q, BoxList *l) {
  int t = TY(st);
  if (t == T_AIR) return;
  if (t == T_HEAD) {
    int f = metaOf(st) & 7; P3 c = toP3(s, p);
    if (f < 6) for (int i = 0; i < 2; i++) {
      const float *h = HEADBOX[f][i];
      AABB b = bbAt(c, h[0], h[1], h[2], h[3], h[4], h[5]);
      if (bbHits(q, &b)) addBox(s, l, b);
    }
    return;
  }
  if (t == T_SLAB) s->slabTop = B2(st);                                    /* [BlockHalfSlab]: sets the shared bounds first */
  AABB b;
  if (getCollisionBB(s, p, st, &b) && bbHits(q, &b)) addBox(s, l, b);
}
/* @ref C-only [H]: absolute BlockPos -> grid index */
static inline Pos posAt(St *s, int x, int y, int z) { P3 q = {x, y, z}; return toIx(s, q); }

/* ------------------------------------------------------------------ chunk entity lists and queries */
/* @ref Java: [Chunk:464-487] (no Lean model: linked directly) */
static void chunkAdd(St *s, Ent *e) {   /* Chunk.addEntity [Chunk] */
  int k = mhFloor(e->p[1] / 16.0); if (k < 0) k = 0; if (k > 15) k = 15;
  e->added = 1; e->cc[0] = mhFloor(e->p[0] / 16.0); e->cc[1] = k; e->cc[2] = mhFloor(e->p[2] / 16.0); e->seq = ++s->entSeq;
}
/* @ref C-only [H]: order of Chunk entity lists: chunk x, chunk z, section, insertion (seq) */
static int entCmp(const Ent *a, const Ent *b) {
  for (int i = 0; i < 3; i++) { int j = i == 0 ? 0 : i == 1 ? 2 : 1; if (a->cc[j] != b->cc[j]) return a->cc[j] < b->cc[j] ? -1 : 1; }
  return a->seq < b->seq ? -1 : a->seq > b->seq;
}
/* @ref C-only [H]: entity is one of the four minecart types */
static inline int isCart(const Ent *e) { return e->type >= E_CART; }
/* getEntitiesInAABBexcluding / getEntitiesWithinAABB [World:2304-2364, Chunk:762-806]: chunks x then z, sections up, list order.
   kind: 0 all (minus excl), 1 minecarts, 2 alive inventories (EntitySelectors.selectInventories) */
/* @ref Java: [World:1982-1984] [Chunk:595-627] (no Lean model: linked directly) */
static int entQuery(St *s, int excl, AABB q, int kind, int *out) {
  int x0 = mhFloor((q.lo[0] - 2.0) / 16.0), x1 = mhFloor((q.hi[0] + 2.0) / 16.0), z0 = mhFloor((q.lo[2] - 2.0) / 16.0), z1 = mhFloor((q.hi[2] + 2.0) / 16.0);
  int y0 = mhFloor((q.lo[1] - 2.0) / 16.0), y1 = mhFloor((q.hi[1] + 2.0) / 16.0);
  y0 = y0 < 0 ? 0 : y0 > 15 ? 15 : y0; y1 = y1 < 0 ? 0 : y1 > 15 ? 15 : y1;
  int n = 0;
  for (int i = 0; i < s->nent; i++) {
    const Ent *e = &s->ents[i];
    if (!e->added || i == excl || e->cc[0] < x0 || e->cc[0] > x1 || e->cc[2] < z0 || e->cc[2] > z1 || e->cc[1] < y0 || e->cc[1] > y1) continue;
    if (!bbHits(&e->bb, &q)) continue;
    if (kind == 1 && !isCart(e)) continue;
    if (kind == 2 && !((e->type == E_CHEST || e->type == E_HOPPER) && !e->dead)) continue;
    int k = n++;
    while (k > 0 && entCmp(&s->ents[out[k - 1]], e) > 0) { out[k] = out[k - 1]; k--; }
    out[k] = i;
  }
  return n;
}

/* World.getCollidingBoundingBoxes(entity, aabb) [World] */
/* @ref Java: [World:850-888] (no Lean model: linked directly) */
static void collisionBoxes(St *s, int ei, AABB q, BoxList *l) {
  l->n = 0;
  int x0 = mhFloor(q.lo[0]), x1 = mhFloor(q.hi[0] + 1.0);
  int y0 = mhFloor(q.lo[1]), y1 = mhFloor(q.hi[1] + 1.0);
  int z0 = mhFloor(q.lo[2]), z1 = mhFloor(q.hi[2] + 1.0);
  for (int x = x0; x < x1; x++) for (int z = z0; z < z1; z++) for (int y = y0 - 1; y < y1; y++) {
    if (y < 0 || y >= 256) continue;                                        /* air outside the build height */
    Pos p = posAt(s, x, y, z);
    stateBoxes(s, p, get(s, p), &q, l);
  }
  if (ei >= 0 && isCart(&s->ents[ei])) {                                    /* only EntityMinecart.getCollisionBox is non-null [EntityMinecart] */
    int idx[MAXENT]; int n = entQuery(s, ei, bbGrow(q, 0.25, 0.25, 0.25), 0, idx);
    for (int i = 0; i < n; i++) { const Ent *o = &s->ents[idx[i]]; if (isCart(o) && bbHits(&o->bb, &q)) addBox(s, l, o->bb); }
  }
}

/* ------------------------------------------------------------------ Entity basics */
/* @ref Java: [Entity:1084-1086] (no Lean model: linked directly) */
static inline double yOff(const Ent *e) { return (double)(e->height / 2.0f); }
/* @ref Java: [Entity:142-149] (no Lean model: linked directly) */
static void setPosition(Ent *e, double x, double y, double z) {
  e->p[0] = x; e->p[1] = y; e->p[2] = z;
  float f = e->width / 2.0f, f1 = e->height;
  double y0 = y - yOff(e);
  e->bb = bbMk(x - (double)f, y0, z - (double)f, x + (double)f, y0 + (double)f1, z + (double)f);
}
/* @ref Java: [Entity:293-553] (no Lean model: linked directly) */
static void resetPositionToBB(Ent *e) { e->p[0] = (e->bb.lo[0] + e->bb.hi[0]) / 2.0; e->p[1] = e->bb.lo[1] + yOff(e); e->p[2] = (e->bb.lo[2] + e->bb.hi[2]) / 2.0; }
static void detectorUpdate(St *s, Pos p, BS st);
/* @ref Java: [Entity:555-574] [BlockDetectorRail:23-30] (no Lean model: linked directly) */
static void doBlockCollisions(St *s, int ei) {   /* [Entity] */
  AABB b = s->ents[ei].bb;
  int x0 = mhFloor(b.lo[0] + 0.001), y0 = mhFloor(b.lo[1] + 0.001), z0 = mhFloor(b.lo[2] + 0.001);
  int x1 = mhFloor(b.hi[0] - 0.001), y1 = mhFloor(b.hi[1] - 0.001), z1 = mhFloor(b.hi[2] - 0.001);
  if (y1 < 0 || y0 > 255) return;                                           /* isAreaLoaded */
  for (int x = x0; x <= x1; x++) for (int y = y0; y <= y1; y++) for (int z = z0; z <= z1; z++) {
    if (y < 0 || y > 255) continue;
    Pos p = posAt(s, x, y, z); BS st = get(s, p);
    if (TY(st) == T_DRAIL && !B1(st)) detectorUpdate(s, p, st);             /* BlockRailDetector.onEntityCollidedWithBlock */
  }
}
/* @ref Java: [Entity:594-603] [EntityFallingSand:127-149] (no Lean model: linked directly) */
static void entFall(St *s, int ei, float dist) {   /* Entity.fall / EntityFallingBlock.fall [EntityFallingBlock] */
  Ent *e = &s->ents[ei];
  if (e->type == E_FALLING && e->hurt && mhCeilF(dist - 1.0f) > 0) OOSW(s, "anvil damage roll");   /* anvil damage roll (unseeded entity Random) */
}
/* @ref Java: [Entity:293-553] (no Lean model: linked directly) */
static void entMove(St *s, int ei, double x, double y, double z) {   /* Entity.moveEntity [Entity] */
  Ent *e = &s->ents[ei];
  double d2 = x, d3 = y, d4 = z;
  static BoxList L; BoxList *l = &L;
  collisionBoxes(s, ei, bbExpand(e->bb, x, y, z), l);
  e = &s->ents[ei];
  for (int k = 0; k < l->n; k++) y = bbCalc(&l->b[k], &e->bb, y, 1);
  e->bb = bbOff(e->bb, 0.0, y, 0.0);
  for (int k = 0; k < l->n; k++) x = bbCalc(&l->b[k], &e->bb, x, 0);
  e->bb = bbOff(e->bb, x, 0.0, 0.0);
  for (int k = 0; k < l->n; k++) z = bbCalc(&l->b[k], &e->bb, z, 2);
  e->bb = bbOff(e->bb, 0.0, 0.0, z);
  /* stepHeight is 0 for every entity here: no step-up */
  resetPositionToBB(e);
  e->cH = d2 != x || d4 != z;
  e->cV = d3 != y;
  e->onGround = e->cV && d3 < 0.0;
  if (e->onGround) {                                                        /* updateFallState [Entity] */
    if (e->fallDistance > 0.0f) entFall(s, ei, e->fallDistance);            /* fall() */
    e = &s->ents[ei];
    e->fallDistance = 0.0f;
  } else if (y < 0.0) e->fallDistance = (float)((double)e->fallDistance - y);
  if (d2 != x) e->m[0] = 0.0;
  if (d4 != z) e->m[2] = 0.0;
  if (d3 != y) e->m[1] = 0.0;
  /* canTriggerWalking false for every entity here */
  doBlockCollisions(s, ei);
}

/* ------------------------------------------------------------------ spawning */
/* @ref C-only [H]: allocates an entity record (fixed capacity, overflow -> 254) */
static int entNew(St *s, int type, float w, float h) {
  if (s->nent >= MAXENT) OVF(s);
  Ent *e = &s->ents[s->nent]; memset(e, 0, sizeof *e);
  e->type = (uint8_t)type; e->width = w; e->height = h; e->enabled = 1; e->ticker = -1;
  return s->nent++;
}
/* @ref Java: [World:777-799] (no Lean model: linked directly) */
static void spawnEntity(St *s, int ei) { chunkAdd(s, &s->ents[ei]); }   /* World.spawnEntityInWorld [World]: chunk + loadedEntityList (array end) */
/* @ref Java: [BlockSand:34-53] [EntityFallingSand:16-18] [EntityFallingSand:20-22] [EntityFallingSand:24-38] (no Lean model: linked directly) */
static void fallingBlockSpawn(St *s, Pos p, BS st) {   /* BlockFalling.checkFallable -> EntityFallingBlock(x + 0.5, y, z + 0.5) */
  P3 c = toP3(s, p);
  int ei = entNew(s, E_FALLING, 0.98f, 0.98f); Ent *e = &s->ents[ei];
  double x = (double)((float)c.x + 0.5f), y = (double)((float)c.y + 0.5f), z = (double)((float)c.z + 0.5f);
  e->tile = st; setPosition(e, x, y, z);                                    /* [BlockSand.tryToFall]: posY = block y + 0.5 */
  e->prev[0] = x; e->prev[1] = y; e->prev[2] = z;
  e->hurt = TY(st) == T_ANVIL;                                              /* BlockAnvil.onStartFalling */
  spawnEntity(s, ei);
}
/* @ref Java: [BlockTNT:47-55] [EntityTNTPrimed:7-12] [EntityTNTPrimed:14-26] (no Lean model: linked directly) */
static void tntPrimeAt(St *s, Pos p) {   /* BlockTNT.explode -> EntityTNTPrimed, ignition angle 0 [H] */
  P3 c = toP3(s, p);
  int ei = entNew(s, E_TNT, 0.98f, 0.98f); Ent *e = &s->ents[ei];
  double x = (double)((float)c.x + 0.5f), y = (double)((float)c.y + 0.5f), z = (double)((float)c.z + 0.5f);
  setPosition(e, x, y, z);
  float f = 0.0f;
  e->m[0] = (double)(-((float)sin((double)f)) * 0.02f); e->m[1] = 0.20000000298023224; e->m[2] = (double)(-((float)cos((double)f)) * 0.02f);
  e->fuse = 80; e->prev[0] = x; e->prev[1] = y; e->prev[2] = z;
  spawnEntity(s, ei);
}

/* ------------------------------------------------------------------ falling block / TNT updates */
/* @ref Java: [EntityFallingSand:55-124] (no Lean model: linked directly) */
static void fallingUpdate(St *s, int ei) {   /* EntityFallingBlock.onUpdate */
  Ent *e = &s->ents[ei];
  memcpy(e->prev, e->p, sizeof e->prev);
  int bt = TY(e->tile);
  e->fallTime++;
  e->m[1] -= 0.03999999910593033;
  entMove(s, ei, e->m[0], e->m[1], e->m[2]);
  e = &s->ents[ei];
  e->m[0] *= 0.9800000190734863; e->m[1] *= 0.9800000190734863; e->m[2] *= 0.9800000190734863;   
  int bx = mhFloor(e->p[0]), by = mhFloor(e->p[1]), bz = mhFloor(e->p[2]);
  if (e->fallTime == 1) {                                                    /* the block is removed after the first move */
    Pos bp = posAt(s, bx, by, bz);
    if (TY(get(s, bp)) != bt) { e->dead = 1; return; }
    setBlockToAir(s, bp);
    e = &s->ents[ei];
  }
  if (e->onGround) {                                                        /* canFallBelow(y - 1) is checked before landing */
    Pos bp1 = posAt(s, bx, by, bz); BS st = get(s, bp1);
    e->m[0] *= 0.699999988079071; e->m[2] *= 0.699999988079071; e->m[1] *= -0.5;
    if (TY(st) != T_MOVING) {
      e->dead = 1;
      if (!e->dontSet) {
        int may = ((isRailT(TY(st)) || TY(st) == T_LEVER) && bt == T_ANVIL) || st == AIR;   /* anvil may replace Material.circuits */          /* World.canBlockBePlaced [World] */
        if (may && get(s, rel(bp1, D_DOWN, 1)) != AIR) setBlockState(s, bp1, s->ents[ei].tile, 3);
      }
    }
  } else if ((e->fallTime > 100 && (by < 1 || by > 256)) || e->fallTime > 600) e->dead = 1;   /*; drop: doEntityDrops off */
}
/* @ref Java: [EntityTNTPrimed:43-66] (no Lean model: linked directly) */
static void tntUpdate(St *s, int ei) {   /* EntityTNTPrimed.onUpdate */
  Ent *e = &s->ents[ei];
  memcpy(e->prev, e->p, sizeof e->prev);
  e->m[1] -= 0.03999999910593033;
  entMove(s, ei, e->m[0], e->m[1], e->m[2]);
  e = &s->ents[ei];
  e->m[0] *= 0.9800000190734863; e->m[1] *= 0.9800000190734863; e->m[2] *= 0.9800000190734863;
  if (e->onGround) { e->m[0] *= 0.699999988079071; e->m[2] *= 0.699999988079071; e->m[1] *= -0.5; }
  if (e->fuse-- <= 0) OOSW(s, "tnt explosion");                             /* post-decrement; explode: out of scope */
}

/* ------------------------------------------------------------------ minecarts */
typedef struct { const char *name; int max, id; } Item;
static const Item ITEMS[] = {{"", 0, 0}, {"stone", 64, 1}, {"dirt", 64, 3}, {"cobblestone", 64, 4}, {"redstone", 64, 331}, {"iron_ingot", 64, 265},
  {"ender_pearl", 16, 368}, {"snowball", 16, 332}, {"egg", 16, 344}, {"bucket", 16, 325}, {"diamond_sword", 1, 276}, {"iron_shovel", 1, 256}, {"saddle", 1, 329}};
#define NITEMS ((int)(sizeof ITEMS / sizeof ITEMS[0]))
/* @ref Java: [EntityMinecartHopper:33-35] (no Lean model: linked directly) */
static int cartSize(const Ent *e) { return e->type == E_CHEST ? 27 : e->type == E_HOPPER ? 5 : 0; }   /* [EntityMinecartChest:33-35, EntityMinecartHopper:48-50] */
/* @ref Java: [Container:486-504] (no Lean model: linked directly) */
static int calcRedstone(const Ent *e) {   /* Container.calcRedstoneFromInventory [Container] */
  int i = 0, n = cartSize(e); float f = 0.0f;
  for (int j = 0; j < n; j++) if (e->ic[j]) { int m = ITEMS[e->ik[j]].max < 64 ? ITEMS[e->ik[j]].max : 64; f += (float)e->ic[j] / (float)m; ++i; }
  f = f / (float)n;
  return mhFloor(f * 14.0f) + (i > 0 ? 1 : 0);
}
static const int MATRIX[10][2][3] = {{{0, 0, -1}, {0, 0, 1}}, {{-1, 0, 0}, {1, 0, 0}}, {{-1, -1, 0}, {1, 0, 0}}, {{-1, 0, 0}, {1, -1, 0}},
  {{0, 0, -1}, {0, -1, 1}}, {{0, -1, -1}, {0, 0, 1}}, {{0, 0, 1}, {1, 0, 0}}, {{0, 0, 1}, {-1, 0, 0}}, {{0, 0, -1}, {-1, 0, 0}}, {{0, 0, -1}, {1, 0, 0}}};
/* @ref C-only [H]: block state at absolute coordinates (air outside y 0..255) */
static inline BS getAt(St *s, int x, int y, int z) { return (y >= 0 && y < 256) ? get(s, posAt(s, x, y, z)) : AIR; }
/* @ref Java: [EntityMinecart:501-559] (no Lean model: linked directly) */
static int cartGetPos(St *s, double x, double y, double z, double *o) {   /* func_70489_a [EntityMinecart] */
  int i = mhFloor(x), j = mhFloor(y), k = mhFloor(z);
  if (isRailT(TY(getAt(s, i, j - 1, k)))) --j;
  BS st = getAt(s, i, j, k);
  if (!isRailT(TY(st))) return 0;
  const int (*a)[3] = MATRIX[XV(st)];
  double d0 = (double)i + 0.5 + (double)a[0][0] * 0.5, d1 = (double)j + 0.5 + (double)a[0][1] * 0.5, d2 = (double)k + 0.5 + (double)a[0][2] * 0.5;
  double d3 = (double)i + 0.5 + (double)a[1][0] * 0.5, d4 = (double)j + 0.5 + (double)a[1][1] * 0.5, d5 = (double)k + 0.5 + (double)a[1][2] * 0.5;
  double d6 = d3 - d0, d7 = (d4 - d1) * 2.0, d8 = d5 - d2, d9;
  if (d6 == 0.0) d9 = z - (double)k;
  else if (d8 == 0.0) d9 = x - (double)i;
  else { double d10 = x - d0, d11 = z - d2; d9 = (d10 * d6 + d11 * d8) * 2.0; }
  x = d0 + d6 * d9; y = d1 + d7 * d9; z = d2 + d8 * d9;
  if (d7 < 0.0) ++y;
  if (d7 > 0.0) y += 0.5;
  o[0] = x; o[1] = y; o[2] = z;
  return 1;
}
/* @ref Java: [EntityMinecart:489-499] [EntityMinecartContainer:207-213] [EntityMinecartFurnace:71-90] (no Lean model: linked directly) */
static void cartApplyDrag(Ent *e) {
  if (e->type == E_CHEST || e->type == E_HOPPER) {                         /* [EntityMinecartContainer] */
    float f = 0.98f; int i = 15 - calcRedstone(e); f += (float)i * 0.001f;
    e->m[0] *= (double)f; e->m[1] *= 0.0; e->m[2] *= (double)f; return;
  }
  if (e->type == E_FURNACE) {                                              /* [EntityMinecartFurnace] */
    double d0 = e->pushX * e->pushX + e->pushZ * e->pushZ;
    if (d0 > 1.0E-4) {
      d0 = (double)mhSqrt(d0); e->pushX /= d0; e->pushZ /= d0;
      e->m[0] *= 0.800000011920929; e->m[1] *= 0.0; e->m[2] *= 0.800000011920929;
      e->m[0] += e->pushX * 0.05; e->m[2] += e->pushZ * 0.05;
    } else { e->m[0] *= 0.9800000190734863; e->m[1] *= 0.0; e->m[2] *= 0.9800000190734863; }
  }
  e->m[0] *= 0.9599999785423279; e->m[1] *= 0.0; e->m[2] *= 0.9599999785423279;   /* [EntityMinecart] (not ridden) */
}
/* @ref Java: [EntityMinecart:319-487] [EntityMinecartFurnace:53-68] (no Lean model: linked directly) */
static void cartMoveAlongTrack(St *s, int ei, Pos pos, BS st) {   /* [EntityMinecart] + furnace [EntityMinecartFurnace] */
  Ent *e = &s->ents[ei];
  P3 c = toP3(s, pos);
  e->fallDistance = 0.0f;
  double v0[3]; int hv0 = cartGetPos(s, e->p[0], e->p[1], e->p[2], v0);
  e->p[1] = (double)c.y;
  int flag = 0, flag1 = 0, sh = XV(st);
  if (TY(st) == T_PRAIL) { flag = B1(st); flag1 = !flag; }
  switch (sh) {
    case RS_AE: e->m[0] -= 0.0078125; ++e->p[1]; break;
    case RS_AW: e->m[0] += 0.0078125; ++e->p[1]; break;
    case RS_AN: e->m[2] += 0.0078125; ++e->p[1]; break;
    case RS_AS: e->m[2] -= 0.0078125; ++e->p[1]; break;
  }
  const int (*a)[3] = MATRIX[sh];
  double d1 = (double)(a[1][0] - a[0][0]), d2 = (double)(a[1][2] - a[0][2]), d3 = sqrt(d1 * d1 + d2 * d2);
  double d4 = e->m[0] * d1 + e->m[2] * d2;
  if (d4 < 0.0) { d1 = -d1; d2 = -d2; }
  double d5 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]);
  if (d5 > 2.0) d5 = 2.0;
  e->m[0] = d5 * d1 / d3; e->m[2] = d5 * d2 / d3;
  if (flag1) {
    double d17 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]);
    if (d17 < 0.03) { e->m[0] *= 0.0; e->m[1] *= 0.0; e->m[2] *= 0.0; }
    else { e->m[0] *= 0.5; e->m[1] *= 0.0; e->m[2] *= 0.5; }
  }
  double d18 = (double)c.x + 0.5 + (double)a[0][0] * 0.5, d19 = (double)c.z + 0.5 + (double)a[0][2] * 0.5;
  double d20 = (double)c.x + 0.5 + (double)a[1][0] * 0.5, d21 = (double)c.z + 0.5 + (double)a[1][2] * 0.5;
  d1 = d20 - d18; d2 = d21 - d19;
  double d10;
  if (d1 == 0.0) { e->p[0] = (double)c.x + 0.5; d10 = e->p[2] - (double)c.z; }
  else if (d2 == 0.0) { e->p[2] = (double)c.z + 0.5; d10 = e->p[0] - (double)c.x; }
  else { double d11 = e->p[0] - d18, d12 = e->p[2] - d19; d10 = (d11 * d1 + d12 * d2) * 2.0; }
  e->p[0] = d18 + d1 * d10; e->p[2] = d19 + d2 * d10;
  setPosition(e, e->p[0], e->p[1] + yOff(e), e->p[2]);
  double d22 = e->m[0], d23 = e->m[2], d13 = 0.4;
  d22 = mhClamp(d22, -d13, d13); d23 = mhClamp(d23, -d13, d13);
  entMove(s, ei, d22, 0.0, d23);
  e = &s->ents[ei];
  if (a[0][1] != 0 && mhFloor(e->p[0]) - c.x == a[0][0] && mhFloor(e->p[2]) - c.z == a[0][2]) setPosition(e, e->p[0], e->p[1] + (double)a[0][1], e->p[2]);
  else if (a[1][1] != 0 && mhFloor(e->p[0]) - c.x == a[1][0] && mhFloor(e->p[2]) - c.z == a[1][2]) setPosition(e, e->p[0], e->p[1] + (double)a[1][1], e->p[2]);
  cartApplyDrag(e);
  double v1[3]; int hv1 = cartGetPos(s, e->p[0], e->p[1], e->p[2], v1);
  if (hv1 && hv0) {
    double d14 = (v0[1] - v1[1]) * 0.05;
    d5 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]);
    if (d5 > 0.0) { e->m[0] = e->m[0] / d5 * (d5 + d14); e->m[2] = e->m[2] / d5 * (d5 + d14); }
    setPosition(e, e->p[0], v1[1], e->p[2]);
  }
  int j = mhFloor(e->p[0]), i = mhFloor(e->p[2]);
  if (j != c.x || i != c.z) { d5 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]); e->m[0] = d5 * (double)(j - c.x); e->m[2] = d5 * (double)(i - c.z); }
  if (flag) {
    double d15 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]);
    if (d15 > 0.01) { e->m[0] += e->m[0] / d15 * 0.06; e->m[2] += e->m[2] / d15 * 0.06; }
    else if (sh == RS_EW) {
      if (isNormalCube(get(s, rel(pos, D_WEST, 1)))) e->m[0] = 0.02;
      else if (isNormalCube(get(s, rel(pos, D_EAST, 1)))) e->m[0] = -0.02;
    } else if (sh == RS_NS) {
      if (isNormalCube(get(s, rel(pos, D_NORTH, 1)))) e->m[2] = 0.02;
      else if (isNormalCube(get(s, rel(pos, D_SOUTH, 1)))) e->m[2] = -0.02;
    }
  }
  if (e->type == E_FURNACE) {                                              /* [EntityMinecartFurnace] */
    double d0 = e->pushX * e->pushX + e->pushZ * e->pushZ;
    if (d0 > 1.0E-4 && e->m[0] * e->m[0] + e->m[2] * e->m[2] > 0.001) {
      d0 = (double)mhSqrt(d0); e->pushX /= d0; e->pushZ /= d0;
      if (e->pushX * e->m[0] + e->pushZ * e->m[2] < 0.0) { e->pushX = 0.0; e->pushZ = 0.0; }
      else { e->pushX = e->m[0]; e->pushZ = e->m[2]; }
    }
  }
}
/* @ref Java: [EntityMinecart:288-317] (no Lean model: linked directly) */
static void cartMoveDerailed(St *s, int ei) {   /* [EntityMinecart] */
  Ent *e = &s->ents[ei]; double d0 = 0.4;
  e->m[0] = mhClamp(e->m[0], -d0, d0); e->m[2] = mhClamp(e->m[2], -d0, d0);
  if (e->onGround) { e->m[0] *= 0.5; e->m[1] *= 0.5; e->m[2] *= 0.5; }
  entMove(s, ei, e->m[0], e->m[1], e->m[2]);
  e = &s->ents[ei];
  if (!e->onGround) { e->m[0] *= 0.949999988079071; e->m[1] *= 0.949999988079071; e->m[2] *= 0.949999988079071; }
}
/* @ref Java: [Vec3:40-45] (no Lean model: linked directly) */
static void vnorm(double *v) { double d = (double)mhSqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (d < 1.0E-4) v[0] = v[1] = v[2] = 0.0; else { v[0] /= d; v[1] /= d; v[2] /= d; } }
/* @ref Java: [EntityMinecart:589-668] (no Lean model: linked directly) */
static void cartCollide(St *s, int ti, int oi) {   /* ents[ti].applyEntityCollision(ents[oi]) [EntityMinecart] */
  Ent *t = &s->ents[ti], *o = &s->ents[oi];
  double d0 = o->p[0] - t->p[0], d1 = o->p[2] - t->p[2], d2 = d0 * d0 + d1 * d1;
  if (!(d2 >= 9.999999747378752E-5)) return;
  d2 = (double)mhSqrt(d2); d0 = d0 / d2; d1 = d1 / d2;
  double d3 = 1.0 / d2; if (d3 > 1.0) d3 = 1.0;
  d0 = d0 * d3; d1 = d1 * d3; d0 = d0 * 0.10000000149011612; d1 = d1 * 0.10000000149011612;
  d0 = d0 * (double)(1.0f - 0.0f); d1 = d1 * (double)(1.0f - 0.0f); d0 = d0 * 0.5; d1 = d1 * 0.5;
  double a[3] = {o->p[0] - t->p[0], 0.0, o->p[2] - t->p[2]}; vnorm(a);
  float rad = t->yaw * 3.1415927f / 180.0f;                                /* rotationYaw * (float)PI / 180.0F */
  double b[3] = {(double)mhCos(rad), 0.0, (double)mhSin(rad)}; vnorm(b);
  double d6 = fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
  if (d6 < 0.800000011920929) return;
  double d7 = o->m[0] + t->m[0], d8 = o->m[2] + t->m[2];
  int of = o->type == E_FURNACE, tf = t->type == E_FURNACE;
  if (of && !tf) {
    t->m[0] *= 0.20000000298023224; t->m[2] *= 0.20000000298023224;
    t->m[0] += o->m[0] - d0; t->m[1] += 0.0; t->m[2] += o->m[2] - d1;     /* addVelocity */
    o->m[0] *= 0.949999988079071; o->m[2] *= 0.949999988079071;
  } else if (!of && tf) {
    o->m[0] *= 0.20000000298023224; o->m[2] *= 0.20000000298023224;
    o->m[0] += t->m[0] + d0; o->m[1] += 0.0; o->m[2] += t->m[2] + d1;
    t->m[0] *= 0.949999988079071; t->m[2] *= 0.949999988079071;
  } else {
    d7 = d7 / 2.0; d8 = d8 / 2.0;
    t->m[0] *= 0.20000000298023224; t->m[2] *= 0.20000000298023224;
    t->m[0] += d7 - d0; t->m[1] += 0.0; t->m[2] += d8 - d1;
    o->m[0] *= 0.20000000298023224; o->m[2] *= 0.20000000298023224;
    o->m[0] += d7 + d0; o->m[1] += 0.0; o->m[2] += d8 + d1;
  }
}
/* @ref Java: [EntityMinecartHopper:97-108] [TileEntityHopper:192-226] [TileEntityHopper:324-353] (no Lean model: linked directly) */
static int hopperPull(St *s, int ei) {   /* EntityMinecartHopper.func_96112_aD -> TileEntityHopper.captureDroppedItems */
  Ent *e = &s->ents[ei];
  double x = e->p[0], y = e->p[1] + 1.0, z = e->p[2];
  int bx = mhFloor(x), by = mhFloor(y), bz = mhFloor(z);
  if (by >= 0 && by < 256 && hasTileEntity(TY(get(s, posAt(s, bx, by, bz))))) (void)getTileEntity(s, posAt(s, bx, by, bz));   /* not an IInventory */
  int idx[MAXENT]; int n = entQuery(s, -1, bbMk(x, y, z, x + 1.0, y + 1.0, z + 1.0), 2, idx);   /* 1.5: box from the point, not around it */
  if (n == 0) return 0;                                                    /* item entities: none (drops off) */
  if (n >= 2) OOSW(s, "hopper minecart: 2+ sources");                      /* World.rand choice among inventories */
  Ent *src = &s->ents[idx[0]]; e = &s->ents[ei];
  int sn = cartSize(src), empty = 1;
  for (int k = 0; k < sn; k++) if (src->ic[k]) empty = 0;
  if (empty) return 0;
  for (int k = 0; k < sn; k++) {
    if (!src->ic[k]) continue;
    int kind = src->ik[k], cnt = 1;
    src->ic[k]--;                                                          /* decrStackSize(k, 1) */
    for (int j = 0; j < 5 && cnt; j++) {                                   /* putStackInInventoryAllSlots / insertStack */
      if (!e->ic[j]) { e->ik[j] = (uint8_t)kind; e->ic[j] = 1; cnt = 0; }
      else if (e->ik[j] == kind && e->ic[j] <= ITEMS[kind].max) { int m = ITEMS[kind].max - e->ic[j]; if (m > 0) { e->ic[j]++; cnt = 0; } }
    }
    if (!cnt) { if (!src->ic[k]) src->ik[k] = 0; return 1; }
    src->ic[k]++;                                                          /* setInventorySlotContents(k, copy) */
  }
  return 0;
}
/* @ref Java: [EntityMinecart:152-283] [EntityMinecartFurnace:28-42] [EntityMinecartHopper:83-95] [EntityMinecart:285-286] [EntityMinecartHopper:47-52] (no Lean model: linked directly) */
static void cartUpdate(St *s, int ei) {   /* EntityMinecart.onUpdate + subclasses */
  Ent *e = &s->ents[ei];
  if (e->p[1] < -64.0) e->dead = 1;                                        /* kill() [EntityMinecart:189-191, Entity:338-340] */
  memcpy(e->prev, e->p, sizeof e->prev);
  e->m[1] -= 0.03999999910593033;
  int k = mhFloor(e->p[0]), l = mhFloor(e->p[1]), i1 = mhFloor(e->p[2]);
  if (isRailT(TY(getAt(s, k, l - 1, i1)))) --l;
  BS st = getAt(s, k, l, i1);
  if (isRailT(TY(st))) {
    cartMoveAlongTrack(s, ei, posAt(s, k, l, i1), st);
    if (TY(st) == T_ARAIL && s->ents[ei].type == E_HOPPER) {               /* onActivatorRailPass [EntityMinecartHopper] */
      int flag = !B1(st); if (flag != s->ents[ei].enabled) s->ents[ei].enabled = (uint8_t)flag;
    }
  } else cartMoveDerailed(s, ei);
  doBlockCollisions(s, ei);
  e = &s->ents[ei];
  double d0 = e->prev[0] - e->p[0], d2 = e->prev[2] - e->p[2];
  float pitch = 0.0f;
  if (d0 * d0 + d2 * d2 > 0.001) { e->yaw = (float)(jatan2(d2, d0) * 180.0 / 3.14159265358979323846); if (e->inReverse) e->yaw += 180.0f; }
  double d3 = (double)wrapDeg(e->yaw - e->prevYaw);
  if (d3 < -170.0 || d3 >= 170.0) { e->yaw += 180.0f; e->inReverse = !e->inReverse; }
  e->yaw = fmodf(e->yaw, 360.0f); pitch = fmodf(pitch, 360.0f);           /* setRotation [Entity] */
  /*: other minecarts (canBePushed; non-carts are not pushable) -> other.applyEntityCollision(this) */
  int idx[MAXENT]; int n = entQuery(s, ei, bbGrow(e->bb, 0.20000000298023224, 0.0, 0.20000000298023224), 0, idx);
  for (int i = 0; i < n; i++) if (isCart(&s->ents[idx[i]])) cartCollide(s, idx[i], ei);
  e = &s->ents[ei];
  if (e->type == E_FURNACE) {                                              /* [EntityMinecartFurnace] */
    if (e->fuel > 0) --e->fuel;
    if (e->fuel <= 0) { e->pushX = 0.0; e->pushZ = 0.0; }
  }
  if (e->type == E_HOPPER && !e->dead && e->enabled) {                     /* [EntityMinecartHopper] */
    --e->ticker;
    if (!(e->ticker > 0)) { e->ticker = 0; if (hopperPull(s, ei)) s->ents[ei].ticker = 4; }
  }
}

/* ------------------------------------------------------------------ pistons moving entities [TileEntityPiston] */
/* @ref Java: [TileEntityPiston:52-77] (no Lean model: linked directly) */
static void pistonLaunch(St *s, int id, float v1, float v2) {   /* TileEntityPiston.launchWithSlimeBlock [TileEntityPiston] */
  TE *t = &s->tes[id];
  v1 = t->extending ? 1.0f - v1 : v1 - 1.0f;
  AABB bb;
  if (!pistonMovingBB(s, t->pos, t->state, v1, t->facing, &bb)) return;
  if (s->nent == 0) return;
  int idx[MAXENT]; int n = entQuery(s, -1, bb, 0, idx);
  for (int i = 0; i < n; i++) {
    int ei = idx[i];
    t = &s->tes[id];
    int f = t->facing;
    entMove(s, ei, (double)(v2 * (float)DX[f]), (double)(v2 * (float)DY[f]), (double)(v2 * (float)DZ[f]));
  }
}

/* ------------------------------------------------------------------ detector rail search [BlockRailDetector] */
/* @ref Java: [BlockDetectorRail:56-86] (no Lean model: linked directly) */
static int detectorHasCart(St *s, Pos p) {
  P3 c = toP3(s, p);
  AABB q = bbMk((double)((float)c.x + 0.125f), (double)c.y, (double)((float)c.z + 0.125f), (double)((float)(c.x + 1) - 0.125f), (double)((float)(c.y + 1) - 0.125f), (double)((float)(c.z + 1) - 0.125f));
  int idx[MAXENT]; return entQuery(s, -1, q, 1, idx) > 0;
}

/* ------------------------------------------------------------------ entity phase [World] */
/* @ref Java: [World:974-1118] [World:1128-1130] [World:1132-1198] (no Lean model: linked directly) */
static void entityPhase(St *s) {
  for (int i = 0; i < s->nent; i++) {
    Ent *e = &s->ents[i];
    if (!e->dead) {
      e->prevYaw = e->yaw;
      if (e->added) {
        e->ticks++;
        if (e->type == E_FALLING) fallingUpdate(s, i);
        else if (e->type == E_TNT) tntUpdate(s, i);
        else cartUpdate(s, i);
      }
      e = &s->ents[i];
      int i3 = mhFloor(e->p[0] / 16.0), j3 = mhFloor(e->p[1] / 16.0), k3 = mhFloor(e->p[2] / 16.0);
      if (!e->added || e->cc[0] != i3 || e->cc[1] != j3 || e->cc[2] != k3) chunkAdd(s, e);
    }
    if (s->ents[i].dead) { memmove(s->ents + i, s->ents + i + 1, sizeof(Ent) * (size_t)(s->nent - i - 1)); s->nent--; i--; }
  }
}
/* @ref C-only [H]: empties the entity list and resets per-Block mutable minX..maxZ bounds to BOUNDS_INIT for a new run */
static void entReset(St *s) { s->nent = 0; s->entSeq = 0; s->slabTop = 0; }

/* ------------------------------------------------------------------ driver hooks: parsing and printing */
static const char *ECLS[] = {"", "EntityFallingSand", "EntityTNTPrimed", "EntityMinecartEmpty", "EntityMinecartChest", "EntityMinecartHopper", "EntityMinecartFurnace"};
typedef struct { int type; double p[3], m[3]; char kv[24][2][1024]; int nkv; } EntLine;
static EntLine ELINES[MAXENT]; static int NEL;
/* @ref C-only [H]: parses `entity ...` start lines (driver) */
static void entParse(char **tok, int n) {   /* entity <type> x y z mx my mz [k=v ...] */
  if (n < 8 || NEL >= MAXENT) { fprintf(stderr, "bad entity line\n"); exit(2); }
  EntLine *l = &ELINES[NEL++]; memset(l, 0, sizeof *l);
  const char *T[] = {"", "falling_block", "tnt", "minecart", "chest_minecart", "hopper_minecart", "furnace_minecart"};
  for (int i = 1; i <= 6; i++) if (!strcmp(tok[1], T[i])) l->type = i;
  if (!l->type) { fprintf(stderr, "UNSUPPORTED entity %s\n", tok[1]); exit(3); }
  for (int a = 0; a < 3; a++) { l->p[a] = atof(tok[2 + a]); l->m[a] = atof(tok[5 + a]); }
  for (int k = 8; k < n && l->nkv < 24; k++) { char *e = strchr(tok[k], '='); if (!e) continue; *e = 0;
    snprintf(l->kv[l->nkv][0], 1024, "%s", tok[k]); snprintf(l->kv[l->nkv][1], 1024, "%s", e + 1); *e = '='; l->nkv++; }
}
static const char *ekv(EntLine *l, const char *k, const char *d) { for (int i = 0; i < l->nkv; i++) if (!strcmp(l->kv[i][0], k)) return l->kv[i][1]; return d; }
static int parseBlockName(const char *name, BS *o);
/* @ref C-only [H]: builds start-file entities with the same 1.5 constructors as WSim */
static void entInit(St *s) {   /* same construction as oracle/WSim.java addEntity */
  for (int i = 0; i < NEL; i++) {
    EntLine *l = &ELINES[i]; int ei;
    if (l->type == E_FALLING) {
      BS b; if (!parseBlockName(ekv(l, "block", "sand"), &b)) exit(2);
      ei = entNew(s, E_FALLING, 0.98f, 0.98f); Ent *e = &s->ents[ei];
      e->tile = b; setPosition(e, l->p[0], l->p[1] + yOff(e), l->p[2]);     /* input y = box bottom */
      e->hurt = TY(b) == T_ANVIL; e->fallTime = atoi(ekv(l, "time", "1"));
    } else if (l->type == E_TNT) {
      ei = entNew(s, E_TNT, 0.98f, 0.98f); setPosition(&s->ents[ei], l->p[0], l->p[1] + yOff(&s->ents[ei]), l->p[2]);
      s->ents[ei].fuse = atoi(ekv(l, "fuse", "80"));
    } else {
      ei = entNew(s, l->type, 0.98f, 0.7f); Ent *e = &s->ents[ei]; setPosition(e, l->p[0], l->p[1] + yOff(e), l->p[2]);
      e->yaw = (float)atof(ekv(l, "yaw", "0")); e->inReverse = (uint8_t)atoi(ekv(l, "reverse", "0"));
      e->fuel = atoi(ekv(l, "fuel", "0")); e->pushX = atof(ekv(l, "pushx", "0")); e->pushZ = atof(ekv(l, "pushz", "0"));
      e->enabled = (uint8_t)atoi(ekv(l, "enabled", "1"));
      char sl[1024]; snprintf(sl, sizeof sl, "%s", ekv(l, "slots", "")); int j = 0;
      for (char *q = sl, *c; q && j < MC_SLOTS; q = c ? c + 1 : 0, j++) {
        c = strchr(q, ','); if (c) *c = 0;
        char *st = strchr(q, '*'); if (!st || !*q) continue; *st = 0;
        for (int k = 1; k < NITEMS; k++) if (!strcmp(q, ITEMS[k].name)) { s->ents[ei].ik[j] = (uint8_t)k; s->ents[ei].ic[j] = (uint8_t)atoi(st + 1); }
      }
    }
    Ent *e = &s->ents[ei];
    e->m[0] = l->m[0]; e->m[1] = l->m[1]; e->m[2] = l->m[2];
    memcpy(e->prev, e->p, sizeof e->prev);
    spawnEntity(s, ei);
  }
}
/* @ref C-only [H]: double -> raw bits in hex (trace) */
static void hexd(double d, char *o) { uint64_t b; memcpy(&b, &d, 8); sprintf(o, "%llx", (unsigned long long)b); }
/* @ref C-only [H]: trace lines of entities (driver) */
static void entDump(St *s) {
  for (int i = 0; i < s->nent; i++) {
    const Ent *e = &s->ents[i]; char h[6][24], b[160];
    for (int a = 0; a < 3; a++) { hexd(e->p[a], h[a]); hexd(e->m[a], h[3 + a]); }
    uint32_t fd; memcpy(&fd, &e->fallDistance, 4);
    printf("E %s %s %s %s %s %s %s %d %d", ECLS[e->type], h[0], h[1], h[2], h[3], h[4], h[5], e->onGround, (int)fd);
    if (e->type == E_FALLING) { bsStr(e->tile, b); printf(" | %s time=%d", b, e->fallTime); }
    else if (e->type == E_TNT) printf(" | fuse=%d", e->fuse);
    else {
      uint32_t y; memcpy(&y, &e->yaw, 4); printf(" | yaw=%x rev=%d", y, e->inReverse);
      if (e->type == E_FURNACE) { hexd(e->pushX, h[0]); hexd(e->pushZ, h[1]); printf(" fuel=%d push=%s,%s", e->fuel, h[0], h[1]); }
      if (e->type == E_HOPPER) printf(" en=%d tick=%d", e->enabled, e->ticker);
      if (cartSize(e)) { printf(" slots="); for (int j = 0; j < cartSize(e); j++) { if (j) printf(","); if (e->ic[j]) printf("%d*%d", ITEMS[e->ik[j]].id, e->ic[j]); } }
    }
    printf("\n");
  }
}
