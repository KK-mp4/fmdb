/* ument.h: entities of MC1.12/Core_tnt, transcribed from the vanilla 1.12.2 code (refs = lines of ai/Other_MC_version/src_1_12):
   AxisAlignedBB lists (World.getCollisionBoxes [World:1423-1537]), Entity.move [Entity:630-1091], doBlockCollisions [1111-1145],
   EntityFallingBlock [EntityFallingBlock:132-361], EntityTNTPrimed [EntityTNTPrimed:57-207], EntityMinecart [EntityMinecart:241-932] +
   Furnace / Container / Hopper / Empty, TileEntityPiston.moveCollidedEntities_new [TileEntityPiston:139-403] + addCollissionAABBs
   [553-587], entity loop [World:1735-1793, 1962-2060], chunk entity lists [Chunk:801-856, 987-1045].
   Out of scope (code 253): a primed TNT reaching fuse 0 (explosion), an anvil landing with ceil(fallDistance - 1) > 0 (damage roll on
   an unseeded entity Random), a hopper minecart with >= 2 source inventories (World.rand choice).
   Random: the PrimedTnt ignition angle (Math.random) is taken as 0 [H] (oracle forces the same); other draws have no state effect. */
#include "boxes12.h"

/* ------------------------------------------------------------------ MathHelper [MathHelper:27-478] */
/* @ref C-only [H]: raw bits -> float */
static inline float u2f(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
/* @ref C-only [H]: raw bits -> double */
static inline double u2d(uint64_t b) { double f; memcpy(&f, &b, 8); return f; }
/* @ref Java: [MathHelper:27-33] (no Lean model: linked directly) */
static inline float mhSin(float v) { return u2f(SIN_TABLE_BITS[(int)(v * 10430.378f) & 65535]); }
/* @ref Java: [MathHelper:35-38] (no Lean model: linked directly) */
static inline float mhCos(float v) { return u2f(SIN_TABLE_BITS[(int)(v * 10430.378f + 16384.0f) & 65535]); }
/* @ref Java: [MathHelper:45-48] (no Lean model: linked directly) */
static inline float mhSqrt(double v) { return (float)sqrt(v); }
/* @ref Java: [MathHelper:62-66] (no Lean model: linked directly) */
static inline int mhFloor(double v) { int i = (int)v; return v < (double)i ? i - 1 : i; }
/* @ref Java: [MathHelper:90-94] (no Lean model: linked directly) */
static inline int mhCeilF(float v) { int i = (int)v; return v > (float)i ? i + 1 : i; }
/* @ref Java: [MathHelper:96-100] (no Lean model: linked directly) */
static inline int mhCeil(double v) { int i = (int)v; return v > (double)i ? i + 1 : i; }
/* @ref C-only [H]: MathHelper.clamp(double, double, double) */
static inline double mhClamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
/* @ref Java: [MathHelper:471-478] (no Lean model: linked directly) */
static inline double fastInvSqrt(double x) {
  double h = 0.5 * x; int64_t i; memcpy(&i, &x, 8); i = 6910469410427058090LL - (i >> 1); memcpy(&x, &i, 8);
  return x * (1.5 - h * x * x);
}
/* @ref Java: [MathHelper:403-464] (no Lean model: linked directly) */
static double mhAtan2(double y, double x) {
  double d0 = x * x + y * y;
  if (d0 != d0) return d0;
  int f = y < 0.0; if (f) y = -y;
  int f1 = x < 0.0; if (f1) x = -x;
  int f2 = y > x; if (f2) { double t = x; x = y; y = t; }
  double d9 = fastInvSqrt(d0); x *= d9; y *= d9;
  double fb = u2d(FRAC_BIAS_BITS), d2 = fb + y; int64_t bits; memcpy(&bits, &d2, 8);
  int i = (int)bits;
  double d3 = u2d(ASINE_TAB_BITS[i]), d4 = u2d(COS_TAB_BITS[i]), d5 = d2 - fb;
  double d6 = y * d4 - x * d5, d7 = (6.0 + d6 * d6) * d6 * 0.16666666666666666, d8 = d3 + d7;
  if (f2) d8 = (M_PI / 2) - d8;
  if (f1) d8 = M_PI - d8;
  if (f) d8 = -d8;
  return d8;
}
/* @ref Java: [MathHelper:206-220] (no Lean model: linked directly) */
static inline float wrapDeg(float v) { v = fmodf(v, 360.0f); if (v >= 180.0f) v -= 360.0f; if (v < -180.0f) v += 360.0f; return v; }

/* Java Math.min / Math.max on doubles (-0.0 < 0.0) */
/* @ref C-only [H]: Java Math.min(double, double) incl. signed zeros */
static inline double jmin(double a, double b) { if (a == 0.0 && b == 0.0) return signbit(a) || signbit(b) ? -0.0 : 0.0; return a <= b ? a : b; }
/* @ref C-only [H]: Java Math.max(double, double) incl. signed zeros */
static inline double jmax(double a, double b) { if (a == 0.0 && b == 0.0) return signbit(a) && signbit(b) ? -0.0 : 0.0; return a >= b ? a : b; }
/* ------------------------------------------------------------------ AxisAlignedBB [AxisAlignedBB:25-466] */
/* @ref Java: [AxisAlignedBB:25-33] (no Lean model: linked directly) */
static inline AABB bbMk(double x1, double y1, double z1, double x2, double y2, double z2) {
  AABB b = {{jmin(x1, x2), jmin(y1, y2), jmin(z1, z2)}, {jmax(x1, x2), jmax(y1, y2), jmax(z1, z2)}};
  return b;
}
/* @ref Java: [AxisAlignedBB:327-330] (no Lean model: linked directly) */
static inline AABB bbOff(AABB b, double x, double y, double z) { return bbMk(b.lo[0] + x, b.lo[1] + y, b.lo[2] + z, b.hi[0] + x, b.hi[1] + y, b.hi[2] + z); }
/* @ref Java: [AxisAlignedBB:204-241] (no Lean model: linked directly) */
static inline AABB bbExpand(AABB b, double x, double y, double z) {
  double d[3] = {x, y, z}, lo[3], hi[3];
  for (int a = 0; a < 3; a++) { lo[a] = b.lo[a]; hi[a] = b.hi[a]; if (d[a] < 0.0) lo[a] += d[a]; else if (d[a] > 0.0) hi[a] += d[a]; }
  return bbMk(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
}
/* @ref Java: [AxisAlignedBB:275-284] (no Lean model: linked directly) */
static inline AABB bbGrow(AABB b, double x, double y, double z) { return bbMk(b.lo[0] - x, b.lo[1] - y, b.lo[2] - z, b.hi[0] + x, b.hi[1] + y, b.hi[2] + z); }
/* @ref Java: [AxisAlignedBB:313-322] (no Lean model: linked directly) */
static inline AABB bbUnion(AABB a, AABB b) { return bbMk(jmin(a.lo[0], b.lo[0]), jmin(a.lo[1], b.lo[1]), jmin(a.lo[2], b.lo[2]), jmax(a.hi[0], b.hi[0]), jmax(a.hi[1], b.hi[1]), jmax(a.hi[2], b.hi[2])); }
/* @ref Java: [AxisAlignedBB:302-311] (no Lean model: linked directly) */
static inline AABB bbIntersect(AABB a, AABB b) { return bbMk(jmax(a.lo[0], b.lo[0]), jmax(a.lo[1], b.lo[1]), jmax(a.lo[2], b.lo[2]), jmin(a.hi[0], b.hi[0]), jmin(a.hi[1], b.hi[1]), jmin(a.hi[2], b.hi[2])); }
/* @ref Java: [AxisAlignedBB:457-465] (no Lean model: linked directly) */
static inline int bbHits(const AABB *a, const AABB *b) {
  return a->lo[0] < b->hi[0] && a->hi[0] > b->lo[0] && a->lo[1] < b->hi[1] && a->hi[1] > b->lo[1] && a->lo[2] < b->hi[2] && a->hi[2] > b->lo[2];
}
/* calculateX/Y/ZOffset [AxisAlignedBB:347-455] (carpet margin = 0): `this` = the obstacle box t, other = the moving box o */
/* @ref Java: [AxisAlignedBB:347-455] (no Lean model: linked directly) */
static double bbCalc(const AABB *t, const AABB *o, double off, int a) {
  int b = (a + 1) % 3, c = (a + 2) % 3;
  if (!(o->hi[b] > t->lo[b] && o->lo[b] < t->hi[b] && o->hi[c] > t->lo[c] && o->lo[c] < t->hi[c])) return off;
  if (off > 0.0 && o->hi[a] <= t->lo[a]) { double d = t->lo[a] - o->hi[a]; if (d < off) off = d; }
  else if (off < 0.0 && o->lo[a] >= t->hi[a]) { double d = t->hi[a] - o->lo[a]; if (d > off) off = d; }
  return off;
}

/* ------------------------------------------------------------------ block collision boxes (boxes12.h, from the jar) */
typedef struct { BS k; int16_t row; } BoxKey;
static BoxKey BOXHASH[4096];
/* @ref C-only [H]: packed state -> row of the boxes12.h table generated from the jar (matched by state string) */
static int boxRow(BS b) {
  uint32_t h = (b * 2654435761u) >> 20;
  for (;;) {
    BoxKey *e = &BOXHASH[h & 4095];
    if (e->row && e->k == b) return e->row - 1;
    if (!e->row) {
      char st[160]; bsStr(b, st);
      for (int i = 0; i < NBOXROWS; i++) if (!strcmp(BOXROWS[i].st, st)) { e->k = b; e->row = (int16_t)(i + 1); return i; }
      fprintf(stderr, "no collision row for %s\n", st); exit(4);
    }
    h++;
  }
}
#define MAXBOX 512
typedef struct { AABB b[MAXBOX]; int n; } BoxList;
/* @ref C-only [H]: appends to a fixed-capacity box list (overflow -> 254) */
static void addBox(St *s, BoxList *l, AABB b) { if (l->n >= MAXBOX) OVF(s); l->b[l->n++] = b; }
static void stateBoxes(St *s, Pos p, BS st, const AABB *q, BoxList *l, int isActual);
/* TileEntityPiston.addCollissionAABBs [TileEntityPiston:553-587] */
/* @ref Java: [TileEntityPiston:553-587] (no Lean model: linked directly) */
static void pistonTEBoxes(St *s, int id, Pos p, const AABB *q, BoxList *l) {
  TE *t = &s->tes[id];
  if (!t->extending && t->source) stateBoxes(s, p, setB1(t->state, 1), q, l, 0);
  t = &s->tes[id];
  int mdir = t->extending ? t->facing : opp(t->facing);
  if ((double)t->progress >= 1.0 || s->movingEntity != mdir) {
    int i0 = l->n;
    BS st = t->source ? HEADB(0, t->facing, t->extending != (1.0f - t->progress < 0.25f)) : t->state;
    float f = t->extending ? t->progress - 1.0f : 1.0f - t->progress;
    double d0 = (double)((float)DX[t->facing] * f), d1 = (double)((float)DY[t->facing] * f), d2 = (double)((float)DZ[t->facing] * f);
    AABB q2 = bbOff(*q, -d0, -d1, -d2);
    stateBoxes(s, p, st, &q2, l, 1);
    for (int j = i0; j < l->n; j++) l->b[j] = bbOff(l->b[j], d0, d1, d2);
  }
}
/* @ref Java: [Block:509-535] (no Lean model: linked directly) */
static void stateBoxes(St *s, Pos p, BS st, const AABB *q, BoxList *l, int isActual) {   /* IBlockState.addCollisionBoxToList */
  int t = TY(st);
  if (t == T_AIR) return;
  if (t == T_MOVING) {                                         /* [BlockPistonMoving:197-205] */
    int id = getTileEntity(s, p);
    if (id >= 0 && s->tes[id].kind == TE_PISTON) pistonTEBoxes(s, id, p, q, l);
    return;
  }
  if (t == T_WALL && !isActual) st = actualState(s, p, st);    /* [BlockWall:56-66] */
  const BoxRow *r = &BOXROWS[boxRow(st)];
  P3 c = toP3(s, p);
  for (int i = 0; i < r->n; i++) {
    AABB b = bbOff(bbMk(u2d(r->b[i][0]), u2d(r->b[i][1]), u2d(r->b[i][2]), u2d(r->b[i][3]), u2d(r->b[i][4]), u2d(r->b[i][5])), c.x, c.y, c.z);
    if (bbHits(q, &b)) addBox(s, l, b);
  }
}
/* @ref C-only [H]: absolute BlockPos -> grid index */
static inline Pos posAt(St *s, int x, int y, int z) { P3 q = {x, y, z}; return toIx(s, q); }

/* ------------------------------------------------------------------ chunk entity lists and queries */
/* @ref Java: [Chunk:801-831] (no Lean model: linked directly) */
static void chunkAdd(St *s, Ent *e) {   /* Chunk.addEntity [Chunk:801-831] */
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
/* getEntitiesInAABBexcluding / getEntitiesWithinAABB [World:3035-3110]: chunks x then z, sections up, list order.
   kind: 0 all (minus excl), 1 minecarts, 2 alive inventories (HAS_INVENTORY) */
/* @ref Java: [World:3035-3110] (no Lean model: linked directly) */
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

/* World.getCollisionBoxes(entity, aabb) [World:1423-1537] */
/* @ref Java: [World:1423-1537] (no Lean model: linked directly) */
static void collisionBoxes(St *s, int ei, AABB q, BoxList *l) {
  l->n = 0;
  int i0 = mhFloor(q.lo[0]) - 1, j = mhCeil(q.hi[0]) + 1, k = mhFloor(q.lo[1]) - 1, ll = mhCeil(q.hi[1]) + 1, i1 = mhFloor(q.lo[2]) - 1, j1 = mhCeil(q.hi[2]) + 1;
  for (int x = i0; x < j; x++) for (int z = i1; z < j1; z++) {
    int f2 = x == i0 || x == j - 1, f3 = z == i1 || z == j1 - 1;
    if (f2 && f3) continue;
    for (int y = k; y < ll; y++) {
      if ((f2 || f3) && y == ll - 1) continue;
      if (y < 0 || y >= 256) continue;                                    /* air outside the build height */
      Pos p = posAt(s, x, y, z);
      stateBoxes(s, p, get(s, p), &q, l, 0);
    }
  }
  if (ei >= 0 && isCart(&s->ents[ei])) {                                  /* only EntityMinecart.getCollisionBox is non-null [EntityMinecart:115-131] */
    int idx[MAXENT]; int n = entQuery(s, ei, bbGrow(q, 0.25, 0.25, 0.25), 0, idx);
    for (int i = 0; i < n; i++) { const Ent *o = &s->ents[idx[i]]; if (isCart(o) && bbHits(&o->bb, &q)) addBox(s, l, o->bb); }
  }
}

/* ------------------------------------------------------------------ Entity basics */
/* @ref Java: [EntityMinecart:702-710] (no Lean model: linked directly) */
static void setPosition(Ent *e, double x, double y, double z) {   /* Entity.setPosition / EntityMinecart.setPosition */
  e->p[0] = x; e->p[1] = y; e->p[2] = z;
  float f = e->width / 2.0f, f1 = e->height;
  e->bb = bbMk(x - (double)f, y, z - (double)f, x + (double)f, y + (double)f1, z + (double)f);
}
/* @ref Java: [Entity:1093-1099] (no Lean model: linked directly) */
static void resetPositionToBB(Ent *e) { e->p[0] = (e->bb.lo[0] + e->bb.hi[0]) / 2.0; e->p[1] = e->bb.lo[1]; e->p[2] = (e->bb.lo[2] + e->bb.hi[2]) / 2.0; }
static void detectorUpdate(St *s, Pos p, BS st);
/* @ref Java: [Entity:1111-1145] (no Lean model: linked directly) */
static void doBlockCollisions(St *s, int ei) {   /* [Entity:1111-1145] */
  AABB b = s->ents[ei].bb;
  int x0 = mhFloor(b.lo[0] + 0.001), y0 = mhFloor(b.lo[1] + 0.001), z0 = mhFloor(b.lo[2] + 0.001);
  int x1 = mhFloor(b.hi[0] - 0.001), y1 = mhFloor(b.hi[1] - 0.001), z1 = mhFloor(b.hi[2] - 0.001);
  if (y1 < 0 || y0 > 255) return;                                         /* isAreaLoaded */
  for (int x = x0; x <= x1; x++) for (int y = y0; y <= y1; y++) for (int z = z0; z <= z1; z++) {
    if (y < 0 || y > 255) continue;
    Pos p = posAt(s, x, y, z); BS st = get(s, p);
    if (TY(st) == T_DRAIL && !B1(st)) detectorUpdate(s, p, st);            /* BlockRailDetector.onEntityCollision [67-77] */
  }
}
/* @ref Java: [EntityFallingBlock:326-361] (no Lean model: linked directly) */
static void entFall(St *s, int ei, float dist) {   /* Entity.fall / EntityFallingBlock.fall [EntityFallingBlock:326-361] */
  Ent *e = &s->ents[ei];
  if (e->type == E_FALLING && e->hurt && mhCeilF(dist - 1.0f) > 0) OOSW(s, "anvil damage roll");   /* anvil damage roll (unseeded entity Random) */
}
enum { MV_SELF, MV_PISTON };
/* @ref Java: [Entity:630-1091] (no Lean model: linked directly) */
static void entMove(St *s, int ei, int type, double x, double y, double z) {   /* Entity.move [Entity:630-1091] */
  Ent *e = &s->ents[ei];
  if (type == MV_PISTON) {
    int64_t i = s->totalTime;
    if (i != e->pdTime) { e->pd[0] = e->pd[1] = e->pd[2] = 0.0; e->pdTime = i; }
    if (x != 0.0) { double d = mhClamp(x + e->pd[0], -0.51, 0.51); x = d - e->pd[0]; e->pd[0] = d; if (fabs(x) <= 9.999999747378752E-6) return; }
    else if (y != 0.0) { double d = mhClamp(y + e->pd[1], -0.51, 0.51); y = d - e->pd[1]; e->pd[1] = d; if (fabs(y) <= 9.999999747378752E-6) return; }
    else { if (z == 0.0) return; double d = mhClamp(z + e->pd[2], -0.51, 0.51); z = d - e->pd[2]; e->pd[2] = d; if (fabs(z) <= 9.999999747378752E-6) return; }
  }
  double d2 = x, d3 = y, d4 = z;
  static BoxList L; BoxList *l = &L;
  collisionBoxes(s, ei, bbExpand(e->bb, x, y, z), l);
  e = &s->ents[ei];
  if (y != 0.0) { for (int k = 0; k < l->n; k++) y = bbCalc(&l->b[k], &e->bb, y, 1); e->bb = bbOff(e->bb, 0.0, y, 0.0); }
  if (x != 0.0) { for (int k = 0; k < l->n; k++) x = bbCalc(&l->b[k], &e->bb, x, 0); if (x != 0.0) e->bb = bbOff(e->bb, x, 0.0, 0.0); }
  if (z != 0.0) { for (int k = 0; k < l->n; k++) z = bbCalc(&l->b[k], &e->bb, z, 2); if (z != 0.0) e->bb = bbOff(e->bb, 0.0, 0.0, z); }
  /* stepHeight is 0 for every entity here: no step-up [853-953] */
  resetPositionToBB(e);
  e->cH = d2 != x || d4 != z;
  e->cV = d3 != y;
  e->onGround = e->cV && d3 < 0.0;
  int bx = mhFloor(e->p[0]), by = mhFloor(e->p[1] - 0.20000000298023224), bz = mhFloor(e->p[2]);
  BS st = (by >= 0 && by < 256) ? get(s, posAt(s, bx, by, bz)) : AIR;
  if (st == AIR) {
    BS b1 = (by - 1 >= 0 && by - 1 < 256) ? get(s, posAt(s, bx, by - 1, bz)) : AIR;
    if (TY(b1) == T_WALL || TY(b1) == T_GATE) st = b1;
  }
  if (e->onGround) {                                                       /* updateFallState [Entity:1223-1238] */
    if (e->fallDistance > 0.0f) entFall(s, ei, e->fallDistance);           /* onFallenUpon (slime: fall(d, 0)) */
    e = &s->ents[ei];
    e->fallDistance = 0.0f;
  } else if (y < 0.0) e->fallDistance = (float)((double)e->fallDistance - y);
  if (d2 != x) e->m[0] = 0.0;
  if (d4 != z) e->m[2] = 0.0;
  if (d3 != y) {                                                           /* onLanded */
    if (TY(st) == T_SLIME) { if (e->m[1] < 0.0) { e->m[1] = -e->m[1]; e->m[1] *= 0.8; } }   /* [BlockSlime:39-54], not living */
    else e->m[1] = 0.0;
  }
  /* canTriggerWalking false for every entity here */
  doBlockCollisions(s, ei);
}

/* ------------------------------------------------------------------ spawning */
/* @ref C-only [H]: allocates an entity record (fixed capacity, overflow -> 254) */
static int entNew(St *s, int type, float w, float h) {
  if (s->nent >= MAXENT) OVF(s);
  Ent *e = &s->ents[s->nent]; memset(e, 0, sizeof *e);
  e->type = (uint8_t)type; e->width = w; e->height = h; e->pdTime = 0; e->enabled = 1; e->ticker = -1;
  return s->nent++;
}
/* @ref Java: [World:1282-1311] (no Lean model: linked directly) */
static void spawnEntity(St *s, int ei) { chunkAdd(s, &s->ents[ei]); }   /* World.spawnEntity [World:1282-1311]: chunk + loadedEntityList (array end) */
/* @ref Java: [EntityFallingBlock:72-91] (no Lean model: linked directly) */
static void fallingBlockSpawn(St *s, Pos p, BS st) {   /* BlockFalling.checkFallable [56-88] -> EntityFallingBlock(x + 0.5, y, z + 0.5) [72-91] */
  P3 c = toP3(s, p);
  int ei = entNew(s, E_FALLING, 0.98f, 0.98f); Ent *e = &s->ents[ei];
  double x = (double)c.x + 0.5, y = (double)c.y, z = (double)c.z + 0.5;
  e->tile = st; setPosition(e, x, y + (double)((1.0f - e->height) / 2.0f), z);
  e->prev[0] = x; e->prev[1] = y; e->prev[2] = z;
  e->hurt = TY(st) == T_ANVIL;                                             /* BlockAnvil.onStartFalling [152-155] */
  spawnEntity(s, ei);
}
/* @ref Java: [BlockTNT:89-101] (no Lean model: linked directly) */
static void tntPrimeAt(St *s, Pos p) {   /* BlockTNT.explode [89-101] -> EntityTNTPrimed [57-86], ignition angle 0 [H] */
  P3 c = toP3(s, p);
  int ei = entNew(s, E_TNT, 0.98f, 0.98f); Ent *e = &s->ents[ei];
  double x = (double)((float)c.x + 0.5f), y = (double)c.y, z = (double)((float)c.z + 0.5f);
  setPosition(e, x, y, z);
  float f = 0.0f;
  e->m[0] = (double)(-((float)sin((double)f)) * 0.02f); e->m[1] = 0.20000000298023224; e->m[2] = (double)(-((float)cos((double)f)) * 0.02f);
  e->fuse = 80; e->prev[0] = x; e->prev[1] = y; e->prev[2] = z;
  spawnEntity(s, ei);
}

/* ------------------------------------------------------------------ falling block / TNT updates */
/* @ref Java: [EntityFallingBlock:132-324] (no Lean model: linked directly) */
static void fallingUpdate(St *s, int ei) {   /* EntityFallingBlock.onUpdate [132-324] (carpet options off) */
  Ent *e = &s->ents[ei];
  memcpy(e->prev, e->p, sizeof e->prev);
  int bt = TY(e->tile);
  if (e->fallTime++ == 0) {
    Pos bp = posAt(s, mhFloor(e->p[0]), mhFloor(e->p[1]), mhFloor(e->p[2]));
    if (TY(get(s, bp)) == bt) setBlockToAir(s, bp);
    else { s->ents[ei].dead = 1; return; }
    e = &s->ents[ei];
  }
  e->m[1] -= 0.03999999910593033;
  entMove(s, ei, MV_SELF, e->m[0], e->m[1], e->m[2]);
  e = &s->ents[ei];
  int bx = mhFloor(e->p[0]), by = mhFloor(e->p[1]), bz = mhFloor(e->p[2]);
  if (!e->onGround) {
    if ((e->fallTime > 100 && (by < 1 || by > 256)) || e->fallTime > 600) e->dead = 1;   /* drop: doEntityDrops off */
  } else {
    Pos bp1 = posAt(s, bx, by, bz); BS st = get(s, bp1);
    int ly = mhFloor(e->p[1] - 0.009999999776482582);
    BS below = (ly >= 0 && ly < 256) ? get(s, posAt(s, mhFloor(e->p[0]), ly, mhFloor(e->p[2]))) : AIR;
    if (below == AIR) { e->onGround = 0; return; }                         /* canFallThrough: air only in this block set */
    e->m[0] *= 0.699999988079071; e->m[2] *= 0.699999988079071; e->m[1] *= -0.5;
    if (TY(st) != T_MOVING) {
      e->dead = 1;
      if (!e->dontSet) {
        int may = (isRailT(TY(st)) && bt == T_ANVIL) || st == AIR;           /* World.mayPlace [World:3197-3215] */
        if (may && get(s, rel(bp1, D_DOWN, 1)) != AIR) setBlockState(s, bp1, s->ents[ei].tile, 3);
      }
    }
  }
  e = &s->ents[ei];
  e->m[0] *= 0.9800000190734863; e->m[1] *= 0.9800000190734863; e->m[2] *= 0.9800000190734863;
}
/* @ref Java: [EntityTNTPrimed:113-207] (no Lean model: linked directly) */
static void tntUpdate(St *s, int ei) {   /* EntityTNTPrimed.onUpdate [113-207] */
  Ent *e = &s->ents[ei];
  memcpy(e->prev, e->p, sizeof e->prev);
  e->m[1] -= 0.03999999910593033;
  entMove(s, ei, MV_SELF, e->m[0], e->m[1], e->m[2]);
  e = &s->ents[ei];
  e->m[0] *= 0.9800000190734863; e->m[1] *= 0.9800000190734863; e->m[2] *= 0.9800000190734863;
  if (e->onGround) { e->m[0] *= 0.699999988079071; e->m[2] *= 0.699999988079071; e->m[1] *= -0.5; }
  if (--e->fuse <= 0) OOSW(s, "tnt explosion");                                              /* explode: out of scope */
}

/* ------------------------------------------------------------------ minecarts */
typedef struct { const char *name; int max; } Item;
static const Item ITEMS[] = {{"", 0}, {"stone", 64}, {"dirt", 64}, {"cobblestone", 64}, {"redstone", 64}, {"iron_ingot", 64},
  {"ender_pearl", 16}, {"snowball", 16}, {"egg", 16}, {"bucket", 16}, {"diamond_sword", 1}, {"iron_shovel", 1}, {"saddle", 1}};
#define NITEMS ((int)(sizeof ITEMS / sizeof ITEMS[0]))
/* @ref Java: [EntityMinecartHopper:57-60] (no Lean model: linked directly) */
static int cartSize(const Ent *e) { return e->type == E_CHEST ? 27 : e->type == E_HOPPER ? 5 : 0; }
/* @ref Java: [Container:809-834] (no Lean model: linked directly) */
static int calcRedstone(const Ent *e) {   /* Container.calcRedstoneFromInventory [Container:809-834] */
  int i = 0, n = cartSize(e); float f = 0.0f;
  for (int j = 0; j < n; j++) if (e->ic[j]) { int m = ITEMS[e->ik[j]].max < 64 ? ITEMS[e->ik[j]].max : 64; f += (float)e->ic[j] / (float)m; ++i; }
  f = f / (float)n;
  return mhFloor(f * 14.0f) + (i > 0 ? 1 : 0);
}
static const int MATRIX[10][2][3] = {{{0, 0, -1}, {0, 0, 1}}, {{-1, 0, 0}, {1, 0, 0}}, {{-1, -1, 0}, {1, 0, 0}}, {{-1, 0, 0}, {1, -1, 0}},
  {{0, 0, -1}, {0, -1, 1}}, {{0, -1, -1}, {0, 0, 1}}, {{0, 0, 1}, {1, 0, 0}}, {{0, 0, 1}, {-1, 0, 0}}, {{0, 0, -1}, {-1, 0, 0}}, {{0, 0, -1}, {1, 0, 0}}};
/* @ref Java: [EntityMinecart:431-434] (no Lean model: linked directly) */
static inline double cartMaxSpeed(const Ent *e) { return e->type == E_FURNACE ? 0.2 : 0.4; }
/* @ref C-only [H]: block state at absolute coordinates (air outside y 0..255) */
static inline BS getAt(St *s, int x, int y, int z) { return (y >= 0 && y < 256) ? get(s, posAt(s, x, y, z)) : AIR; }
/* @ref Java: [EntityMinecart:713-776] (no Lean model: linked directly) */
static int cartGetPos(St *s, double x, double y, double z, double *o) {   /* getPos [EntityMinecart:713-776] */
  int i = mhFloor(x), j = mhFloor(y), k = mhFloor(z);
  if (isRailT(TY(getAt(s, i, j - 1, k)))) --j;
  BS st = getAt(s, i, j, k);
  if (!isRailT(TY(st))) return 0;
  const int (*a)[3] = MATRIX[XV(st)];
  double d0 = (double)i + 0.5 + (double)a[0][0] * 0.5, d1 = (double)j + 0.0625 + (double)a[0][1] * 0.5, d2 = (double)k + 0.5 + (double)a[0][2] * 0.5;
  double d3 = (double)i + 0.5 + (double)a[1][0] * 0.5, d4 = (double)j + 0.0625 + (double)a[1][1] * 0.5, d5 = (double)k + 0.5 + (double)a[1][2] * 0.5;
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
/* @ref Java: [EntityMinecartContainer:255-268] (no Lean model: linked directly) */
static void cartApplyDrag(Ent *e) {
  if (e->type == E_CHEST || e->type == E_HOPPER) {                         /* [EntityMinecartContainer:255-268] (no loot table) */
    float f = 0.98f; int i = 15 - calcRedstone(e); f += (float)i * 0.001f;
    e->m[0] *= (double)f; e->m[1] *= 0.0; e->m[2] *= (double)f; return;
  }
  if (e->type == E_FURNACE) {                                              /* [EntityMinecartFurnace:124-148] */
    double d0 = e->pushX * e->pushX + e->pushZ * e->pushZ;
    if (d0 > 1.0E-4) {
      d0 = (double)mhSqrt(d0); e->pushX /= d0; e->pushZ /= d0;
      e->m[0] *= 0.800000011920929; e->m[1] *= 0.0; e->m[2] *= 0.800000011920929;
      e->m[0] += e->pushX * 1.0; e->m[2] += e->pushZ * 1.0;
    } else { e->m[0] *= 0.9800000190734863; e->m[1] *= 0.0; e->m[2] *= 0.9800000190734863; }
  }
  e->m[0] *= 0.9599999785423279; e->m[1] *= 0.0; e->m[2] *= 0.9599999785423279;   /* [EntityMinecart:683-697] (not ridden) */
}
/* @ref Java: [EntityMinecart:470-681] (no Lean model: linked directly) */
static void cartMoveAlongTrack(St *s, int ei, Pos pos, BS st) {   /* [EntityMinecart:470-681] + furnace [EntityMinecartFurnace:99-122] */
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
  setPosition(e, e->p[0], e->p[1], e->p[2]);
  double d22 = e->m[0], d23 = e->m[2], d13 = cartMaxSpeed(e);
  d22 = mhClamp(d22, -d13, d13); d23 = mhClamp(d23, -d13, d13);
  entMove(s, ei, MV_SELF, d22, 0.0, d23);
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
  if (e->type == E_FURNACE) {                                              /* [EntityMinecartFurnace:99-122] */
    double d0 = e->pushX * e->pushX + e->pushZ * e->pushZ;
    if (d0 > 1.0E-4 && e->m[0] * e->m[0] + e->m[2] * e->m[2] > 0.001) {
      d0 = (double)mhSqrt(d0); e->pushX /= d0; e->pushZ /= d0;
      if (e->pushX * e->m[0] + e->pushZ * e->m[2] < 0.0) { e->pushX = 0.0; e->pushZ = 0.0; }
      else { double dd = d0 / cartMaxSpeed(e); e->pushX *= dd; e->pushZ *= dd; }
    }
  }
}
/* @ref Java: [EntityMinecart:446-468] (no Lean model: linked directly) */
static void cartMoveDerailed(St *s, int ei) {   /* [EntityMinecart:446-468] */
  Ent *e = &s->ents[ei]; double d0 = cartMaxSpeed(e);
  e->m[0] = mhClamp(e->m[0], -d0, d0); e->m[2] = mhClamp(e->m[2], -d0, d0);
  if (e->onGround) { e->m[0] *= 0.5; e->m[1] *= 0.5; e->m[2] *= 0.5; }
  entMove(s, ei, MV_SELF, e->m[0], e->m[1], e->m[2]);
  e = &s->ents[ei];
  if (!e->onGround) { e->m[0] *= 0.949999988079071; e->m[1] *= 0.949999988079071; e->m[2] *= 0.949999988079071; }
}
/* @ref C-only [H]: Vec3d.normalize (MathHelper.sqrt, < 1.0E-4 -> zero) */
static void vnorm(double *v) { double d = (double)mhSqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (d < 1.0E-4) v[0] = v[1] = v[2] = 0.0; else { v[0] /= d; v[1] /= d; v[2] /= d; } }
/* @ref Java: [EntityMinecart:825-915] (no Lean model: linked directly) */
static void cartCollide(St *s, int ti, int oi) {   /* ents[ti].applyEntityCollision(ents[oi]) [EntityMinecart:825-915] */
  Ent *t = &s->ents[ti], *o = &s->ents[oi];
  double d0 = o->p[0] - t->p[0], d1 = o->p[2] - t->p[2], d2 = d0 * d0 + d1 * d1;
  if (!(d2 >= 9.999999747378752E-5)) return;
  d2 = (double)mhSqrt(d2); d0 = d0 / d2; d1 = d1 / d2;
  double d3 = 1.0 / d2; if (d3 > 1.0) d3 = 1.0;
  d0 = d0 * d3; d1 = d1 * d3; d0 = d0 * 0.10000000149011612; d1 = d1 * 0.10000000149011612;
  d0 = d0 * (double)(1.0f - 0.0f); d1 = d1 * (double)(1.0f - 0.0f); d0 = d0 * 0.5; d1 = d1 * 0.5;
  double a[3] = {o->p[0] - t->p[0], 0.0, o->p[2] - t->p[2]}; vnorm(a);
  double b[3] = {(double)mhCos(t->yaw * 0.017453292f), 0.0, (double)mhSin(t->yaw * 0.017453292f)}; vnorm(b);
  double d6 = fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
  if (d6 < 0.800000011920929) return;
  double d7 = o->m[0] + t->m[0], d8 = o->m[2] + t->m[2];
  int of = o->type == E_FURNACE, tf = t->type == E_FURNACE;
  if (of && !tf) {
    t->m[0] *= 0.20000000298023224; t->m[2] *= 0.20000000298023224;
    t->m[0] += o->m[0] - d0; t->m[1] += 0.0; t->m[2] += o->m[2] - d1;   /* addVelocity */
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
/* @ref Java: [TileEntityHopper:439-537] (no Lean model: linked directly) */
static int hopperPull(St *s, int ei) {   /* EntityMinecartHopper.captureDroppedItems -> TileEntityHopper.pullItems [439-537] */
  Ent *e = &s->ents[ei];
  double x = e->p[0], y = e->p[1] + 0.5 + 1.0, z = e->p[2];
  int bx = mhFloor(x), by = mhFloor(y), bz = mhFloor(z);
  if (by >= 0 && by < 256 && hasTileEntity(TY(get(s, posAt(s, bx, by, bz))))) (void)getTileEntity(s, posAt(s, bx, by, bz));   /* not an IInventory */
  int idx[MAXENT]; int n = entQuery(s, -1, bbMk(x - 0.5, y - 0.5, z - 0.5, x + 0.5, y + 0.5, z + 0.5), 2, idx);
  if (n == 0) return 0;                                                    /* item entities: none (drops off) */
  if (n >= 2) OOSW(s, "hopper minecart: 2+ sources");                                                      /* World.rand choice among inventories */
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
/* @ref Java: [EntityMinecart:241-427] (no Lean model: linked directly) */
static void cartUpdate(St *s, int ei) {   /* EntityMinecart.onUpdate [241-427] + subclasses */
  Ent *e = &s->ents[ei];
  memcpy(e->prev, e->p, sizeof e->prev);
  e->m[1] -= 0.03999999910593033;
  int k = mhFloor(e->p[0]), l = mhFloor(e->p[1]), i1 = mhFloor(e->p[2]);
  if (isRailT(TY(getAt(s, k, l - 1, i1)))) --l;
  BS st = getAt(s, k, l, i1);
  if (isRailT(TY(st))) {
    cartMoveAlongTrack(s, ei, posAt(s, k, l, i1), st);
    if (TY(st) == T_ARAIL && s->ents[ei].type == E_HOPPER) {               /* onActivatorRailPass [EntityMinecartHopper:75-83] */
      int flag = !B1(st); if (flag != s->ents[ei].enabled) s->ents[ei].enabled = (uint8_t)flag;
    }
  } else cartMoveDerailed(s, ei);
  doBlockCollisions(s, ei);
  e = &s->ents[ei];
  double d0 = e->prev[0] - e->p[0], d2 = e->prev[2] - e->p[2];
  float pitch = 0.0f;
  if (d0 * d0 + d2 * d2 > 0.001) { e->yaw = (float)(mhAtan2(d2, d0) * 180.0 / M_PI); if (e->inReverse) e->yaw += 180.0f; }
  double d3 = (double)wrapDeg(e->yaw - e->prevYaw);
  if (d3 < -170.0 || d3 >= 170.0) { e->yaw += 180.0f; e->inReverse = !e->inReverse; }
  e->yaw = fmodf(e->yaw, 360.0f); pitch = fmodf(pitch, 360.0f);           /* setRotation */
  /* both branches of [392-421] reduce to: other minecarts (canBePushed; non-carts are not pushable) -> other.applyEntityCollision(this) */
  int idx[MAXENT]; int n = entQuery(s, ei, bbGrow(e->bb, 0.20000000298023224, 0.0, 0.20000000298023224), e->type == E_CART && e->m[0] * e->m[0] + e->m[2] * e->m[2] > 0.01 ? 0 : 0, idx);
  for (int i = 0; i < n; i++) if (isCart(&s->ents[idx[i]])) cartCollide(s, idx[i], ei);
  e = &s->ents[ei];
  if (e->type == E_FURNACE) {                                              /* [EntityMinecartFurnace:58-82] */
    if (e->fuel > 0) --e->fuel;
    if (e->fuel <= 0) { e->pushX = 0.0; e->pushZ = 0.0; }
  }
  if (e->type == E_HOPPER && !e->dead && e->enabled) {                     /* [EntityMinecartHopper:136-164] */
    int bx = mhFloor(e->p[0]), by = mhFloor(e->p[1]), bz = mhFloor(e->p[2]);
    if (bx == 0 && by == 0 && bz == 0) --e->ticker; else e->ticker = 0;   /* lastPosition is always BlockPos.ORIGIN */
    if (!(e->ticker > 0)) { e->ticker = 0; if (hopperPull(s, ei)) s->ents[ei].ticker = 4; }
  }
}

/* ------------------------------------------------------------------ pistons moving entities [TileEntityPiston:139-403] */
/* @ref Java: [TileEntityPiston:345-367] (no Lean model: linked directly) */
static AABB moveArea(AABB b, int d, double v) {
  double d0 = v * (double)(d == D_UP || d == D_SOUTH || d == D_EAST ? 1 : -1), d1 = jmin(d0, 0.0), d2 = jmax(d0, 0.0);
  switch (d) {
    case D_WEST: return bbMk(b.lo[0] + d1, b.lo[1], b.lo[2], b.lo[0] + d2, b.hi[1], b.hi[2]);
    case D_EAST: return bbMk(b.hi[0] + d1, b.lo[1], b.lo[2], b.hi[0] + d2, b.hi[1], b.hi[2]);
    case D_DOWN: return bbMk(b.lo[0], b.lo[1] + d1, b.lo[2], b.hi[0], b.lo[1] + d2, b.hi[2]);
    case D_NORTH: return bbMk(b.lo[0], b.lo[1], b.lo[2] + d1, b.hi[0], b.hi[1], b.lo[2] + d2);
    case D_SOUTH: return bbMk(b.lo[0], b.lo[1], b.hi[2] + d1, b.hi[0], b.hi[1], b.hi[2] + d2);
    default: return bbMk(b.lo[0], b.hi[1] + d1, b.lo[2], b.hi[0], b.hi[1] + d2, b.hi[2]);
  }
}
/* @ref Java: [TileEntityPiston:325-337] (no Lean model: linked directly) */
static double getMovement(AABB a, int d, AABB b) {
  int ax = AXIS[d], pos = d == D_UP || d == D_SOUTH || d == D_EAST;
  return pos ? a.hi[ax] - b.lo[ax] : b.hi[ax] - a.lo[ax];
}
/* @ref Java: [TileEntityPiston:339-343] (no Lean model: linked directly) */
static AABB moveByPos(St *s, const TE *t, AABB b) {
  double d0 = (double)(t->extending ? t->progress - 1.0f : 1.0f - t->progress);
  P3 c = toP3(s, t->pos);
  return bbOff(b, (double)c.x + d0 * (double)DX[t->facing], (double)c.y + d0 * (double)DY[t->facing], (double)c.z + d0 * (double)DZ[t->facing]);
}
/* @ref Java: [TileEntityPiston:139-215] (no Lean model: linked directly) */
static void pistonMoveEntities(St *s, int id, float f) {
  if (s->nent == 0) return;                                                /* the entity query would be empty */
  TE *t = &s->tes[id];
  int dir = t->extending ? t->facing : opp(t->facing);
  double d0 = (double)(f - t->progress);
  BS cr = (!t->extending && t->source) ? HEADB(TY(t->state) == T_STICKY, FA(t->state), 0) : t->state;   /* getCollisionRelatedBlockState */
  static BoxList L; L.n = 0;
  AABB unit = bbMk(0, 0, 0, 1, 1, 1);
  if (TY(cr) == T_MOVING) return;
  /* addCollisionBoxToList at BlockPos.ORIGIN: boxes of cr at (0,0,0) */
  { const BoxRow *r = TY(cr) == T_AIR ? 0 : &BOXROWS[boxRow(cr)];
    for (int i = 0; r && i < r->n; i++) { AABB b = bbOff(bbMk(u2d(r->b[i][0]), u2d(r->b[i][1]), u2d(r->b[i][2]), u2d(r->b[i][3]), u2d(r->b[i][4]), u2d(r->b[i][5])), 0, 0, 0);
      if (bbHits(&unit, &b)) addBox(s, &L, b); } }
  if (!L.n) return;
  AABB mm = bbMk(0, 0, 0, 1, 1, 1);
  { double lo[3] = {0, 0, 0}, hi[3] = {1, 1, 1};
    for (int i = 0; i < L.n; i++) for (int a = 0; a < 3; a++) { lo[a] = jmin(L.b[i].lo[a], lo[a]); hi[a] = jmax(L.b[i].hi[a], hi[a]); }
    mm = bbMk(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]); }
  AABB bb = moveByPos(s, t, mm);
  int idx[MAXENT]; int n = entQuery(s, -1, bbUnion(moveArea(bb, dir, d0), bb), 0, idx);
  int slime = TY(t->state) == T_SLIME;
  int64_t ids[MAXENT]; for (int i = 0; i < n; i++) ids[i] = s->ents[idx[i]].seq;
  for (int i = 0; i < n; i++) {
    int ei = -1; for (int k = 0; k < s->nent; k++) if (s->ents[k].seq == ids[i] && s->ents[k].added) { ei = k; break; }
    if (ei < 0) continue;
    Ent *e = &s->ents[ei];
    if (slime) { if (AXIS[dir] == 0) e->m[0] = (double)DX[dir]; else if (AXIS[dir] == 1) e->m[1] = (double)DY[dir]; else e->m[2] = (double)DZ[dir]; }
    double d1 = 0.0;
    for (int j = 0; j < L.n; j++) {
      t = &s->tes[id];
      AABB a1 = moveArea(moveByPos(s, t, L.b[j]), dir, d0);
      if (bbHits(&a1, &s->ents[ei].bb)) { d1 = jmax(d1, getMovement(a1, dir, s->ents[ei].bb)); if (d1 >= d0) break; }
    }
    if (d1 > 0.0) {
      d1 = jmin(d1, d0) + 0.01;
      s->movingEntity = dir;
      entMove(s, ei, MV_PISTON, d1 * (double)DX[dir], d1 * (double)DY[dir], d1 * (double)DZ[dir]);
      s->movingEntity = -1;
      t = &s->tes[id];
      if (!t->extending && t->source) {                                    /* fixEntityWithinPistonBase [369-388] */
        AABB eb = s->ents[ei].bb; P3 c = toP3(s, t->pos);
        AABB fb = bbMk(c.x, c.y, c.z, c.x + 1.0, c.y + 1.0, c.z + 1.0);
        if (bbHits(&eb, &fb)) {
          int od = opp(dir);
          double a0 = getMovement(fb, od, eb) + 0.01, a1 = getMovement(fb, od, bbIntersect(eb, fb)) + 0.01;
          if (fabs(a0 - a1) < 0.01) {
            a0 = jmin(a0, d0) + 0.01;
            s->movingEntity = dir;
            entMove(s, ei, MV_PISTON, a0 * (double)DX[od], a0 * (double)DY[od], a0 * (double)DZ[od]);
            s->movingEntity = -1;
          }
        }
      }
    }
  }
}

/* ------------------------------------------------------------------ detector rail search [BlockRailDetector:118-229] */
/* @ref Java: [BlockRailDetector:225-229] (no Lean model: linked directly) */
static int detectorHasCart(St *s, Pos p) {
  P3 c = toP3(s, p);
  AABB q = bbMk((double)((float)c.x + 0.2f), (double)c.y, (double)((float)c.z + 0.2f), (double)((float)(c.x + 1) - 0.2f), (double)((float)(c.y + 1) - 0.2f), (double)((float)(c.z + 1) - 0.2f));
  int idx[MAXENT]; return entQuery(s, -1, q, 1, idx) > 0;
}

/* ------------------------------------------------------------------ entity phase [World:1735-1793; 1962-2060] */
/* @ref Java: [World:1735-1793] (no Lean model: linked directly) */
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
/* @ref C-only [H]: empties the entity list for a new run */
static void entReset(St *s) { s->nent = 0; s->entSeq = 0; s->movingEntity = -1; }

/* ------------------------------------------------------------------ driver hooks: parsing and printing */
static const char *ECLS[] = {"", "EntityFallingBlock", "EntityTNTPrimed", "EntityMinecartEmpty", "EntityMinecartChest", "EntityMinecartHopper", "EntityMinecartFurnace"};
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
/* @ref C-only [H]: builds start-file entities with the same constructors as WSim */
static void entInit(St *s) {   /* same construction as oracle/WSim.java addEntity */
  for (int i = 0; i < NEL; i++) {
    EntLine *l = &ELINES[i]; int ei;
    if (l->type == E_FALLING) {
      BS b; if (!parseBlockName(ekv(l, "block", "sand"), &b)) exit(2);
      ei = entNew(s, E_FALLING, 0.98f, 0.98f); Ent *e = &s->ents[ei];
      e->tile = b; setPosition(e, l->p[0], l->p[1] + (double)((1.0f - e->height) / 2.0f), l->p[2]);
      e->hurt = TY(b) == T_ANVIL; e->fallTime = atoi(ekv(l, "time", "1"));
    } else if (l->type == E_TNT) {
      ei = entNew(s, E_TNT, 0.98f, 0.98f); setPosition(&s->ents[ei], l->p[0], l->p[1], l->p[2]);
      s->ents[ei].fuse = atoi(ekv(l, "fuse", "80"));
    } else {
      ei = entNew(s, l->type, 0.98f, 0.7f); Ent *e = &s->ents[ei]; setPosition(e, l->p[0], l->p[1], l->p[2]);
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
      if (cartSize(e)) { printf(" slots="); for (int j = 0; j < cartSize(e); j++) { if (j) printf(","); if (e->ic[j]) printf("%s*%d", ITEMS[e->ik[j]].name, e->ic[j]); } }
    }
    printf("\n");
  }
}
