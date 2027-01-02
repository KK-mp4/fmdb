/* bent.h: entities of MCB1.7.3/Core_rails, transcribed from b1.7.3 (refs = lines of ai/Other_MC_version/src_b173/net/minecraft/src):
   AxisAlignedBB [AxisAlignedBB:1-227], World.getCollidingBoundingBoxes [World:878-916], getEntitiesWithinAABB* [World:1899-1933],
   Entity.moveEntity [Entity:253-497], EntityMinecart.onUpdate [EntityMinecart:185-513] (+ func_514_g / applyEntityCollision),
   TileEntityPiston.func_31010_a [TileEntityPiston:74-98], World.updateEntities entity part [World:1094-1146, 1198-1261], chunk entity lists
   [Chunk:350-389, 476-497]. Entities: EntityMinecart (types 0 empty, 1 chest, 2 furnace) and EntityBoat [EntityBoat:1-354] (type 3, no water in the model, no riders); EntityItem drops are
   ignored [H] (the oracle drops them in World.entityJoinedWorld). Rotation: yaw (and the flip flag field_856_i) is modelled exactly [EntityMinecart:465-490] with Java 8's Math.atan2 = fdlibm
   (jatan2 below); it never feeds back into the physics. Pitch is always 0 (set to 0.0F every update) and is not traced.
   Random: Entity.rand of a minecart is a java.util.Random; only the furnace cart draws (nextInt(4)): implemented with the exact LCG, seeded from
   the start file (the oracle seeds the same way). */
#define F32(x) ((double)(x##f))
/* @ref Java: [MathHelper:27-30] (no Lean model: linked directly) */
static inline int mhFloor(double v) { int i = (int)v; return v < (double)i ? i - 1 : i; }
/* @ref Java: [MathHelper:18-20] (no Lean model: linked directly) */
static inline double mhSqrtD(double v) { return (double)(float)sqrt(v); }
/* java.util.Random LCG (48 bit) */
/* @ref C-only [H]: java.util.Random seed scrambling */
static inline int64_t jrSeed(int64_t seed) { return (seed ^ 0x5DEECE66DLL) & ((1LL << 48) - 1); }
/* @ref C-only [H]: java.util.Random.next(bits) */
static inline int jrNext(int64_t *st, int bits) { *st = (*st * 0x5DEECE66DLL + 0xBLL) & ((1LL << 48) - 1); return (int)(int32_t)(uint32_t)(*st >> (48 - bits)); }
/* @ref C-only [H]: Random.nextInt(4) (bound is a power of two) */
static inline int jrNextInt4(int64_t *st) { return (int)((4 * (int64_t)jrNext(st, 31)) >> 31); }
/* @ref C-only [H]: java.util.Random.nextFloat draw (next(24)); value unused (boat splash particles [EntityBoat:231-249]) */
static inline void jrNextFloat(int64_t *st) { (void)jrNext(st, 24); }
/* @ref C-only [H]: java.util.Random.nextInt(2) draw (next(31), power-of-two bound); value unused (boat splash particles) */
static inline void jrNextInt2(int64_t *st) { (void)jrNext(st, 31); }
/* @ref C-only [H]: java.util.Random.nextBoolean draw (next(1)); value unused (boat splash particles) */
static inline void jrNextBool(int64_t *st) { (void)jrNext(st, 1); }

/* ------------------------------------------------------------------ Java 8 Math.atan2 = StrictMath.atan2 = fdlibm 5.3 (e_atan2.c, s_atan.c) */
/* @ref C-only [H]: high 32-bit word of a double (fdlibm __HI), used by jatan / jatan2 */
static inline int32_t fdHi(double d) { uint64_t b; memcpy(&b, &d, 8); return (int32_t)(b >> 32); }
/* @ref C-only [H]: low 32-bit word of a double (fdlibm __LO), used by jatan2 */
static inline uint32_t fdLo(double d) { uint64_t b; memcpy(&b, &d, 8); return (uint32_t)b; }
static const double ATANHI[4] = {4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01, 1.57079632679489655800e+00};
static const double ATANLO[4] = {2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17, 6.12323399573676603587e-17};
static const double AT[11] = {3.33333333333329318027e-01, -1.99999999998764832476e-01, 1.42857142725034663711e-01, -1.11111104054623557880e-01,
  9.09088713343650656196e-02, -7.69187620504482999495e-02, 6.66107313738753120669e-02, -5.83357013379057348645e-02,
  4.97687799461593236017e-02, -3.65315727442169155270e-02, 1.62858201153657823623e-02};
/* @ref C-only [H]: fdlibm 5.3 s_atan.c = Java 8 StrictMath.atan (JDK native); checked bit-exact vs Java 8 Math.atan2 on 400k inputs */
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
/* @ref C-only [H]: fdlibm 5.3 e_atan2.c = Java 8 StrictMath.atan2, which Math.atan2 delegates to; used for the minecart yaw [EntityMinecart:469]; checked bit-exact vs Java 8 on 400k inputs */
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

/* ------------------------------------------------------------------ AxisAlignedBB */
/* @ref Java: [AxisAlignedBB:56-88] (no Lean model: linked directly) */
static inline AABB bbExpandCoord(AABB b, double x, double y, double z) {   /* addCoord [AxisAlignedBB:56-88] */
  double d[3] = {x, y, z};
  for (int a = 0; a < 3; a++) { if (d[a] < 0.0) b.lo[a] += d[a]; if (d[a] > 0.0) b.hi[a] += d[a]; }
  return b;
}
/* @ref Java: [AxisAlignedBB:90-98] (no Lean model: linked directly) */
static inline AABB bbGrow(AABB b, double x, double y, double z) { return bbMk(b.lo[0] - x, b.lo[1] - y, b.lo[2] - z, b.hi[0] + x, b.hi[1] + y, b.hi[2] + z); }   /* expand [90-98] */
/* calculateX/Y/ZOffset [AxisAlignedBB:104-180]: `t` = the obstacle (this), `o` = the moving box */
/* @ref Java: [AxisAlignedBB:104-180] (no Lean model: linked directly) */
static double bbCalc(const AABB *t, const AABB *o, double off, int a) {
  int b = (a + 1) % 3, c = (a + 2) % 3;
  if (o->hi[b] <= t->lo[b] || o->lo[b] >= t->hi[b]) return off;
  if (o->hi[c] <= t->lo[c] || o->lo[c] >= t->hi[c]) return off;
  if (off > 0.0 && o->hi[a] <= t->lo[a]) { double d = t->lo[a] - o->hi[a]; if (d < off) off = d; }
  if (off < 0.0 && o->lo[a] >= t->hi[a]) { double d = t->hi[a] - o->lo[a]; if (d > off) off = d; }
  return off;
}

/* ------------------------------------------------------------------ chunk entity lists */
/* @ref Java: [Chunk:350-373] (no Lean model: linked directly) */
static void chunkAddEntity(St *s, Ent *e) {
  int k = mhFloor(e->p[1] / 16.0); if (k < 0) k = 0; if (k >= 8) k = 7;
  e->added = 1; e->cc[0] = mhFloor(e->p[0] / 16.0); e->cc[1] = k; e->cc[2] = mhFloor(e->p[2] / 16.0); e->seq = ++s->entSeq;
}
/* @ref C-only [H]: order of the chunk entity lists: chunk x, chunk z, y section, insertion order */
static int entCmp(const Ent *a, const Ent *b) {
  if (a->cc[0] != b->cc[0]) return a->cc[0] < b->cc[0] ? -1 : 1;
  if (a->cc[2] != b->cc[2]) return a->cc[2] < b->cc[2] ? -1 : 1;
  if (a->cc[1] != b->cc[1]) return a->cc[1] < b->cc[1] ? -1 : 1;
  return a->seq < b->seq ? -1 : a->seq > b->seq;
}
/* World.getEntitiesWithinAABBExcludingEntity [World:1899-1915] / getEntitiesWithinAABB(EntityMinecart) [World:1917-1933]: chunk x, chunk z,
   section, insertion order; every entity here is a minecart. excl = index or -1 */
/* @ref Java: [World:1899-1933] (no Lean model: linked directly) */
static int entQuery(St *s, int excl, AABB q, int *out) {
  int x0 = mhFloor((q.lo[0] - 2.0) / 16.0), x1 = mhFloor((q.hi[0] + 2.0) / 16.0), z0 = mhFloor((q.lo[2] - 2.0) / 16.0), z1 = mhFloor((q.hi[2] + 2.0) / 16.0);
  int y0 = mhFloor((q.lo[1] - 2.0) / 16.0), y1 = mhFloor((q.hi[1] + 2.0) / 16.0);
  if (y0 < 0) y0 = 0;
  if (y1 >= 8) y1 = 7;
  int n = 0;
  for (int i = 0; i < s->nent; i++) {
    const Ent *e = &s->ents[i];
    if (!e->added || i == excl || e->cc[0] < x0 || e->cc[0] > x1 || e->cc[2] < z0 || e->cc[2] > z1 || e->cc[1] < y0 || e->cc[1] > y1) continue;
    if (!bbHits(&e->bb, &q)) continue;
    int k = n++;
    while (k > 0 && entCmp(&s->ents[out[k - 1]], e) > 0) { out[k] = out[k - 1]; k--; }
    out[k] = i;
  }
  return n;
}
/* @ref Java: [BlockDetectorRail:52-80] (no Lean model: linked directly) */
static int detectorHasCart(St *s, int x, int y, int z) {
  AABB q = bbMk((double)((float)x + 0.125f), (double)y, (double)((float)z + 0.125f), (double)((float)(x + 1) - 0.125f), (double)y + 0.25, (double)((float)(z + 1) - 0.125f));
  int idx[MAXENT]; int n = entQuery(s, -1, q, idx);
  for (int i = 0; i < n; i++) if (s->ents[idx[i]].type != 3) return 1;     /* getEntitiesWithinAABB(EntityMinecart.class) */
  return 0;
}
/* @ref Java: [World:878-916] (no Lean model: linked directly) */
static void collisionBoxes(St *s, int ei, AABB q, BoxList *l) {
  l->n = 0;
  int x0 = mhFloor(q.lo[0]), x1 = mhFloor(q.hi[0] + 1.0), y0 = mhFloor(q.lo[1]), y1 = mhFloor(q.hi[1] + 1.0), z0 = mhFloor(q.lo[2]), z1 = mhFloor(q.hi[2] + 1.0);
  for (int x = x0; x < x1; x++) for (int z = z0; z < z1; z++) for (int y = y0 - 1; y < y1; y++) {
    int id = getId(s, x, y, z);
    if (id != 0) blockColliding(s, id, x, y, z, &q, l);
  }
  int idx[MAXENT]; int n = entQuery(s, ei, bbGrow(q, 0.25, 0.25, 0.25), idx);
  for (int i = 0; i < n; i++) {
    const Ent *o = &s->ents[idx[i]];
    if (o->type == 3 && bbHits(&o->bb, &q)) addBox(s, l, o->bb);          /* other.getBoundingBox(): boat = its bb [EntityBoat:41-43], minecart null */
    if (bbHits(&o->bb, &q)) addBox(s, l, o->bb);                           /* mover.getCollisionBox(other) = other's bb [EntityMinecart:54-56, EntityBoat:36-38] */
  }
}

/* ------------------------------------------------------------------ Entity.setPosition / moveEntity */
/* @ref Java: [Entity:128-135] (no Lean model: linked directly) */
static void setPosition(Ent *e, double x, double y, double z) {
  e->p[0] = x; e->p[1] = y; e->p[2] = z;
  float w2 = e->width / 2.0f, h = e->height;
  double yy = (y - (double)e->yOffset) + 0.0;                                /* + ySize (0) */
  e->bb = bbMk(x - (double)w2, yy, z - (double)w2, x + (double)w2, yy + (double)h, z + (double)w2);
}
/* @ref Java: [Entity:253-497] (no Lean model: linked directly) */
static void entMove(St *s, int ei, double x, double y, double z) {
  Ent *e = &s->ents[ei];
  double x0 = x, y0 = y, z0 = z;
  static BoxList L; BoxList *l = &L;
  collisionBoxes(s, ei, bbExpandCoord(e->bb, x, y, z), l);
  e = &s->ents[ei];
  for (int k = 0; k < l->n; k++) y = bbCalc(&l->b[k], &e->bb, y, 1);
  e->bb.lo[1] += y; e->bb.hi[1] += y;
  for (int k = 0; k < l->n; k++) x = bbCalc(&l->b[k], &e->bb, x, 0);
  e->bb.lo[0] += x; e->bb.hi[0] += x;
  for (int k = 0; k < l->n; k++) z = bbCalc(&l->b[k], &e->bb, z, 2);
  e->bb.lo[2] += z; e->bb.hi[2] += z;
  e->p[0] = (e->bb.lo[0] + e->bb.hi[0]) / 2.0;
  e->p[1] = e->bb.lo[1] + (double)e->yOffset - 0.0;                          /* - ySize (0) */
  e->p[2] = (e->bb.lo[2] + e->bb.hi[2]) / 2.0;
  e->colH = x0 != x || z0 != z;                                            /* [Entity:418] */
  e->onGround = y0 != y && y0 < 0.0;
  if (e->onGround) { e->fallDistance = 0.0f; }                               /* updateFallState [Entity:504-513]; Entity.fall does nothing without a rider */
  else if (y < 0.0) e->fallDistance = (float)((double)e->fallDistance - y);
  if (x0 != x) e->m[0] = 0.0;
  if (y0 != y) e->m[1] = 0.0;
  if (z0 != z) e->m[2] = 0.0;
  /* doBlockCollisions [Entity:461-478]: x, y, z loops */
  int ax = mhFloor(e->bb.lo[0] + 0.001), ay = mhFloor(e->bb.lo[1] + 0.001), az = mhFloor(e->bb.lo[2] + 0.001);
  int bx = mhFloor(e->bb.hi[0] - 0.001), by = mhFloor(e->bb.hi[1] - 0.001), bz = mhFloor(e->bb.hi[2] - 0.001);
  for (int cx = ax; cx <= bx; cx++) for (int cy = ay; cy <= by; cy++) for (int cz = az; cz <= bz; cz++) {
    int id = getId(s, cx, cy, cz);
    if (id == B_DRAIL) detectorCollide(s, cx, cy, cz);                       /* [BlockDetectorRail:23-30] */
    else if (id == B_SOULSAND) { s->ents[ei].m[0] *= 0.4; s->ents[ei].m[2] *= 0.4; }   /* [BlockSoulSand:15-18] */
  }
}

/* ------------------------------------------------------------------ minecart */
static const int MATRIX[10][2][3] = {{{0, 0, -1}, {0, 0, 1}}, {{-1, 0, 0}, {1, 0, 0}}, {{-1, -1, 0}, {1, 0, 0}}, {{-1, 0, 0}, {1, -1, 0}},
  {{0, 0, -1}, {0, -1, 1}}, {{0, -1, -1}, {0, 0, 1}}, {{0, 0, 1}, {1, 0, 0}}, {{0, 0, 1}, {-1, 0, 0}}, {{0, 0, -1}, {-1, 0, 0}}, {{0, 0, -1}, {1, 0, 0}}};   /* [EntityMinecart:15-26] */
/* @ref Java: [EntityMinecart:556-615] (no Lean model: linked directly) */
static int cartRailPos(St *s, double x, double y, double z, double *o) {
  (void)y;
  int i = mhFloor(x), j = mhFloor(o[3]), k = mhFloor(z);
  if (isRailAt(s, i, j - 1, k)) j--;
  int id = getId(s, i, j, k);
  if (!isRailId(id)) return 0;
  int m = getMeta(s, i, j, k);
  if (id == B_PRAIL || id == B_DRAIL) m &= 7;
  const int (*a)[3] = MATRIX[m];
  double d13 = 0.0;
  double d15 = (double)i + 0.5 + (double)a[0][0] * 0.5, d17 = (double)j + 0.5 + (double)a[0][1] * 0.5, d19 = (double)k + 0.5 + (double)a[0][2] * 0.5;
  double d21 = (double)i + 0.5 + (double)a[1][0] * 0.5, d23 = (double)j + 0.5 + (double)a[1][1] * 0.5, d25 = (double)k + 0.5 + (double)a[1][2] * 0.5;
  double d27 = d21 - d15, d29 = (d23 - d17) * 2.0, d31 = d25 - d19;
  if (d27 == 0.0) { x = (double)i + 0.5; d13 = z - (double)k; }
  else if (d31 == 0.0) { z = (double)k + 0.5; d13 = x - (double)i; }
  else { double d33 = x - d15, d35 = z - d19; d13 = (d33 * d27 + d35 * d31) * 2.0; }
  x = d15 + d27 * d13; double yy = d17 + d29 * d13; z = d19 + d31 * d13;
  if (d29 < 0.0) yy++;
  if (d29 > 0.0) yy += 0.5;
  o[0] = x; o[1] = yy; o[2] = z;
  return 1;
}
/* @ref Java: [EntityMinecart:667-739] (no Lean model: linked directly) */
static void cartCollide(St *s, int ti, int oi) {
  Ent *t = &s->ents[ti], *o = &s->ents[oi];
  double d2 = o->p[0] - t->p[0], d4 = o->p[2] - t->p[2], d6 = d2 * d2 + d4 * d4;
  if (!(d6 >= (double)1.0E-4f)) return;
  d6 = mhSqrtD(d6); d2 /= d6; d4 /= d6;
  double d8 = 1.0 / d6; if (d8 > 1.0) d8 = 1.0;
  d2 *= d8; d4 *= d8;
  d2 *= F32(0.1); d4 *= F32(0.1);
  d2 *= (double)(1.0f - 0.0f); d4 *= (double)(1.0f - 0.0f);                  /* entityCollisionReduction 0 */
  d2 *= 0.5; d4 *= 0.5;
  double d10 = o->p[0] - t->p[0], d12 = o->p[2] - t->p[2];
  double d14 = d10 * o->m[2] + d12 * o->prev[0];                             /* the b1.7.3 bug: prevPosX instead of motionX */
  d14 *= d14;
  if (d14 > 5.0) return;
  double d16 = o->m[0] + t->m[0], d18 = o->m[2] + t->m[2];
  if (o->type == 2 && t->type != 2) {
    t->m[0] *= F32(0.2); t->m[2] *= F32(0.2);
    t->m[0] += o->m[0] - d2; t->m[1] += 0.0; t->m[2] += o->m[2] - d4;
    o->m[0] *= F32(0.7); o->m[2] *= F32(0.7);
  } else if (o->type != 2 && t->type == 2) {
    o->m[0] *= F32(0.2); o->m[2] *= F32(0.2);
    o->m[0] += t->m[0] + d2; o->m[1] += 0.0; o->m[2] += t->m[2] + d4;
    t->m[0] *= F32(0.7); t->m[2] *= F32(0.7);
  } else {
    d16 /= 2.0; d18 /= 2.0;
    t->m[0] *= F32(0.2); t->m[2] *= F32(0.2);
    t->m[0] += d16 - d2; t->m[1] += 0.0; t->m[2] += d18 - d4;
    o->m[0] *= F32(0.2); o->m[2] *= F32(0.2);
    o->m[0] += d16 + d2; o->m[1] += 0.0; o->m[2] += d18 + d4;
  }
}
/* @ref Java: [EntityMinecart:185-513] (no Lean model: linked directly) */
static void cartUpdate(St *s, int ei) {
  Ent *e = &s->ents[ei];
  memcpy(e->prev, e->p, sizeof e->prev);
  e->m[1] -= F32(0.04);
  int x = mhFloor(e->p[0]), y = mhFloor(e->p[1]), z = mhFloor(e->p[2]);
  if (isRailAt(s, x, y - 1, z)) y--;
  const double vmax = 0.4, slope = 0.0078125;
  int smoke = 0;
  int id = getId(s, x, y, z);
  if (isRailId(id)) {
    double v10[4]; v10[3] = e->p[1]; int h10 = cartRailPos(s, e->p[0], e->p[1], e->p[2], v10);
    int meta = getMeta(s, x, y, z);
    e->p[1] = (double)y;
    int boost = 0, brake = 0;
    if (id == B_PRAIL) { boost = (meta & 8) != 0; brake = !boost; }
    if (id == B_PRAIL || id == B_DRAIL) meta &= 7;
    if (meta >= 2 && meta <= 5) e->p[1] = (double)(y + 1);
    if (meta == 2) e->m[0] -= slope;
    if (meta == 3) e->m[0] += slope;
    if (meta == 4) e->m[2] += slope;
    if (meta == 5) e->m[2] -= slope;
    const int (*a)[3] = MATRIX[meta];
    double d15 = (double)(a[1][0] - a[0][0]), d17 = (double)(a[1][2] - a[0][2]);
    double d19 = sqrt(d15 * d15 + d17 * d17);
    double d21 = e->m[0] * d15 + e->m[2] * d17;
    if (d21 < 0.0) { d15 = -d15; d17 = -d17; }
    double d23 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]);
    e->m[0] = d23 * d15 / d19; e->m[2] = d23 * d17 / d19;
    if (brake) {
      double d25 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]);
      if (d25 < 0.03) { e->m[0] *= 0.0; e->m[1] *= 0.0; e->m[2] *= 0.0; }
      else { e->m[0] *= 0.5; e->m[1] *= 0.0; e->m[2] *= 0.5; }
    }
    double d57 = 0.0;
    double d27 = (double)x + 0.5 + (double)a[0][0] * 0.5, d29 = (double)z + 0.5 + (double)a[0][2] * 0.5;
    double d31 = (double)x + 0.5 + (double)a[1][0] * 0.5, d33 = (double)z + 0.5 + (double)a[1][2] * 0.5;
    d15 = d31 - d27; d17 = d33 - d29;
    if (d15 == 0.0) { e->p[0] = (double)x + 0.5; d57 = e->p[2] - (double)z; }
    else if (d17 == 0.0) { e->p[2] = (double)z + 0.5; d57 = e->p[0] - (double)x; }
    else { double d35 = e->p[0] - d27, d37 = e->p[2] - d29; d57 = (d35 * d15 + d37 * d17) * 2.0; }
    e->p[0] = d27 + d15 * d57; e->p[2] = d29 + d17 * d57;
    setPosition(e, e->p[0], e->p[1] + (double)e->yOffset, e->p[2]);
    double v59 = e->m[0], v60 = e->m[2];
    if (v59 < -vmax) v59 = -vmax;
    if (v59 > vmax) v59 = vmax;
    if (v60 < -vmax) v60 = -vmax;
    if (v60 > vmax) v60 = vmax;
    entMove(s, ei, v59, 0.0, v60);
    e = &s->ents[ei];
    if (a[0][1] != 0 && mhFloor(e->p[0]) - x == a[0][0] && mhFloor(e->p[2]) - z == a[0][2]) setPosition(e, e->p[0], e->p[1] + (double)a[0][1], e->p[2]);
    else if (a[1][1] != 0 && mhFloor(e->p[0]) - x == a[1][0] && mhFloor(e->p[2]) - z == a[1][2]) setPosition(e, e->p[0], e->p[1] + (double)a[1][1], e->p[2]);
    if (e->type == 2) {
      double d61 = mhSqrtD(e->pushX * e->pushX + e->pushZ * e->pushZ);
      if (d61 > 0.01) {
        smoke = 1; e->pushX /= d61; e->pushZ /= d61;
        double d41 = 0.04;
        e->m[0] *= F32(0.8); e->m[1] *= 0.0; e->m[2] *= F32(0.8);
        e->m[0] = e->m[0] + e->pushX * d41; e->m[2] = e->m[2] + e->pushZ * d41;
      } else { e->m[0] *= F32(0.9); e->m[1] *= 0.0; e->m[2] *= F32(0.9); }
    }
    e->m[0] *= F32(0.96); e->m[1] *= 0.0; e->m[2] *= F32(0.96);
    double v62[4]; v62[3] = e->p[1]; int h62 = cartRailPos(s, e->p[0], e->p[1], e->p[2], v62);
    if (h62 && h10) {
      double d40 = (v10[1] - v62[1]) * 0.05;
      d23 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]);
      if (d23 > 0.0) { e->m[0] = e->m[0] / d23 * (d23 + d40); e->m[2] = e->m[2] / d23 * (d23 + d40); }
      setPosition(e, e->p[0], v62[1], e->p[2]);
    }
    int nx = mhFloor(e->p[0]), nz = mhFloor(e->p[2]);
    if (nx != x || nz != z) { d23 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]); e->m[0] = d23 * (double)(nx - x); e->m[2] = d23 * (double)(nz - z); }
    if (e->type == 2) {
      double d42 = mhSqrtD(e->pushX * e->pushX + e->pushZ * e->pushZ);
      if (d42 > 0.01 && e->m[0] * e->m[0] + e->m[2] * e->m[2] > 0.001) {
        e->pushX /= d42; e->pushZ /= d42;
        if (e->pushX * e->m[0] + e->pushZ * e->m[2] < 0.0) { e->pushX = 0.0; e->pushZ = 0.0; }
        else { e->pushX = e->m[0]; e->pushZ = e->m[2]; }
      }
    }
    if (boost) {
      double d65 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]);
      if (d65 > 0.01) { double d44 = 0.06; e->m[0] = e->m[0] + e->m[0] / d65 * d44; e->m[2] = e->m[2] + e->m[2] / d65 * d44; }
      else if (meta == 1) {
        if (isNormalCube(s, x - 1, y, z)) e->m[0] = 0.02;
        else if (isNormalCube(s, x + 1, y, z)) e->m[0] = -0.02;
      } else if (meta == 0) {
        if (isNormalCube(s, x, y, z - 1)) e->m[2] = 0.02;
        else if (isNormalCube(s, x, y, z + 1)) e->m[2] = -0.02;
      }
    }
  } else {
    if (e->m[0] < -vmax) e->m[0] = -vmax;
    if (e->m[0] > vmax) e->m[0] = vmax;
    if (e->m[2] < -vmax) e->m[2] = -vmax;
    if (e->m[2] > vmax) e->m[2] = vmax;
    if (e->onGround) { e->m[0] *= 0.5; e->m[1] *= 0.5; e->m[2] *= 0.5; }
    entMove(s, ei, e->m[0], e->m[1], e->m[2]);
    e = &s->ents[ei];
    if (!e->onGround) { e->m[0] *= F32(0.95); e->m[1] *= F32(0.95); e->m[2] *= F32(0.95); }
  }
  /* rotation [EntityMinecart:465-490]: rotationPitch = 0 (not traced); yaw from the horizontal move, flipped by 180 on a turn of >= 170 deg */
  {
    double d49 = e->prev[0] - e->p[0], d50 = e->prev[2] - e->p[2];
    if (d49 * d49 + d50 * d50 > 0.001) {
      e->yaw = (float)(jatan2(d50, d49) * 180.0 / 3.141592653589793);
      if (e->flip) e->yaw += 180.0f;
    }
    double d51 = (double)(e->yaw - e->prevYaw);
    while (d51 >= 180.0) d51 -= 360.0;
    while (d51 < -180.0) d51 += 360.0;
    if (d51 < -170.0 || d51 >= 170.0) { e->yaw += 180.0f; e->flip = !e->flip; }
    e->yaw = fmodf(e->yaw, 360.0f);                                          /* setRotation [Entity:123-126] */
  }
  /* [EntityMinecart:491-499]: every other minecart within expand(0.2F, 0, 0.2F) is pushed by this one */
  int idx[MAXENT]; int n = entQuery(s, ei, bbGrow(e->bb, F32(0.2), 0.0, F32(0.2)), idx);
  for (int i = 0; i < n; i++) if (s->ents[idx[i]].type != 3) cartCollide(s, idx[i], ei);   /* instanceof EntityMinecart */
  e = &s->ents[ei];
  if (smoke && jrNextInt4(&e->rnd) == 0) {                                   /* [EntityMinecart:505-512] */
    e->fuel--;
    if (e->fuel < 0) { e->pushX = 0.0; e->pushZ = 0.0; }
  }
}

/* ------------------------------------------------------------------ boat */
/* Entity.applyEntityCollision [Entity:673-697] on boat `t`, pushed by boat `o` (entityCollisionReduction 0, no riders) */
/* @ref Java: [Entity:673-703] (no Lean model: linked directly) */
static void boatCollide(St *s, int ti, int oi) {
  Ent *t = &s->ents[ti], *o = &s->ents[oi];
  double d2 = o->p[0] - t->p[0], d4 = o->p[2] - t->p[2];
  double d6 = fabs(d2) > fabs(d4) ? fabs(d2) : fabs(d4);                    /* MathHelper.abs_max [MathHelper:36-47] */
  if (!(d6 >= (double)0.01f)) return;
  d6 = mhSqrtD(d6); d2 /= d6; d4 /= d6;
  double d8 = 1.0 / d6; if (d8 > 1.0) d8 = 1.0;
  d2 *= d8; d4 *= d8;
  d2 *= F32(0.05); d4 *= F32(0.05);
  d2 *= (double)(1.0f - 0.0f); d4 *= (double)(1.0f - 0.0f);
  t->m[0] += -d2; t->m[1] += 0.0; t->m[2] += -d4;
  o->m[0] += d2; o->m[1] += 0.0; o->m[2] += d4;
}
/* EntityBoat.onUpdate [EntityBoat:128-318], singleplayer branch, no water (every isAABBInMaterial(water) is false), no rider, no snow block */
/* @ref Java: [EntityBoat:128-318] (no Lean model: linked directly) */
static void boatUpdate(St *s, int ei) {
  Ent *e = &s->ents[ei];
  /* super.onUpdate() = Entity.onEntityUpdate [Entity:158-234]: no water / lava / fire in the model; posY < -64 kills (the update continues) */
  if (e->p[1] < -64.0) e->dead = 1;
  memcpy(e->prev, e->p, sizeof e->prev);
  double d2 = 0.0;                                                           /* water fraction of 5 slices [EntityBoat:141-153]: always 0 */
  double d21 = d2 * 2.0 - 1.0;
  e->m[1] += F32(0.04) * d21;
  const double vmax = 0.4;
  if (e->m[0] < -vmax) e->m[0] = -vmax;
  if (e->m[0] > vmax) e->m[0] = vmax;
  if (e->m[2] < -vmax) e->m[2] = -vmax;
  if (e->m[2] > vmax) e->m[2] = vmax;
  if (e->onGround) { e->m[0] *= 0.5; e->m[1] *= 0.5; e->m[2] *= 0.5; }
  entMove(s, ei, e->m[0], e->m[1], e->m[2]);
  e = &s->ents[ei];
  double d6 = sqrt(e->m[0] * e->m[0] + e->m[2] * e->m[2]);
  if (d6 > 0.15)                                                             /* splash particles [EntityBoat:231-249]: only Entity.rand draws matter */
    for (int k = 0; (double)k < 1.0 + d6 * 60.0; k++) { jrNextFloat(&e->rnd); jrNextInt2(&e->rnd); jrNextBool(&e->rnd); }
  if (!e->colH || !(d6 > 0.15)) { e->m[0] *= F32(0.99); e->m[1] *= F32(0.95); e->m[2] *= F32(0.99); }
  else e->dead = 1;                                                          /* breaks; plank / stick drops ignored [H] */
  double d29 = (double)e->yaw;                                               /* rotation [EntityBoat:267-294] */
  double d32 = e->prev[0] - e->p[0], d34 = e->prev[2] - e->p[2];
  if (d32 * d32 + d34 * d34 > 0.001) d29 = (double)(float)(jatan2(d34, d32) * 180.0 / 3.141592653589793);
  double d14 = d29 - (double)e->yaw;
  while (d14 >= 180.0) d14 -= 360.0;
  while (d14 < -180.0) d14 += 360.0;
  if (d14 > 20.0) d14 = 20.0;
  if (d14 < -20.0) d14 = -20.0;
  e->yaw = (float)((double)e->yaw + d14);
  e->yaw = fmodf(e->yaw, 360.0f);                                            /* setRotation [Entity:123-126] */
  int idx[MAXENT]; int n = entQuery(s, ei, bbGrow(e->bb, F32(0.2), 0.0, F32(0.2)), idx);
  for (int i = 0; i < n; i++) if (s->ents[idx[i]].type == 3) boatCollide(s, idx[i], ei);   /* instanceof EntityBoat [EntityBoat:295-303] */
}

/* ------------------------------------------------------------------ TileEntityPiston.func_31010_a [TileEntityPiston:74-98] */
/* @ref Java: [TileEntityPiston:74-98] (no Lean model: linked directly) */
static void pistonTEPushEntities(St *s, int id, float v1, float v2) {
  TE *t = &s->tes[id];
  if (!t->ext) v1 = v1 - 1.0f; else v1 = 1.0f - v1;
  AABB bb;
  if (!pistonMovingBox(s, t->sid, t->x, t->y, t->z, v1, t->facing, &bb)) return;
  int idx[MAXENT]; int n = entQuery(s, -1, bb, idx);
  if (n == 0) return;
  int f = t->facing;
  for (int i = 0; i < n; i++)                                                /* the list is copied first (field_31018_m) */
    entMove(s, idx[i], (double)(v2 * (float)PX[f]), (double)(v2 * (float)PY[f]), (double)(v2 * (float)PZ[f]));
}

/* ------------------------------------------------------------------ entity phase [World:1094-1146, 1198-1261] */
/* @ref Java: [World:1094-1146] (no Lean model: linked directly) */
static void entUpdatePhase(St *s) {
  for (int i = 0; i < s->nent; i++) {
    Ent *e = &s->ents[i];
    if (!e->dead) {
      /* updateEntityWithOptionalForce [World:1198-1261]: all chunks exist */
      e->prevYaw = e->yaw;                                                     /* [World:1206] */
      if (e->added) { if (e->type == 3) boatUpdate(s, i); else cartUpdate(s, i); }
      e = &s->ents[i];
      if (!(e->p[0] == e->p[0]) || !(e->p[1] == e->p[1]) || !(e->p[2] == e->p[2])) OOSW(s, "NaN position");
      int i3 = mhFloor(e->p[0] / 16.0), j3 = mhFloor(e->p[1] / 16.0), k3 = mhFloor(e->p[2] / 16.0);
      if (!e->added || e->cc[0] != i3 || e->cc[1] != j3 || e->cc[2] != k3) chunkAddEntity(s, e);   /* removeEntityAtIndex + addEntity: moves to the end of the list */
    }
    if (s->ents[i].dead) { memmove(s->ents + i, s->ents + i + 1, sizeof(Ent) * (size_t)(s->nent - i - 1)); s->nent--; i--; }
  }
}

/* ------------------------------------------------------------------ driver hooks: parsing and printing */
static const char *KIND[4] = {"minecart", "chest_minecart", "furnace_minecart", "boat"};
typedef struct { int type; double p[3], m[3]; int fuel; double pushX, pushZ; long seed; } EntLine;
static EntLine ELINES[MAXENT]; static int NEL;
/* @ref C-only [H]: parses `entity ...` start lines (driver) */
static void entParse(char **tok, int n) {   /* entity <kind> x y z mx my mz [fuel= pushx= pushz= seed=] */
  if (n < 8 || NEL >= MAXENT) { fprintf(stderr, "bad entity line\n"); exit(2); }
  EntLine *l = &ELINES[NEL++]; memset(l, 0, sizeof *l); l->type = -1;
  for (int i = 0; i < 4; i++) if (!strcmp(tok[1], KIND[i])) l->type = i;
  if (l->type < 0) { fprintf(stderr, "UNSUPPORTED entity %s\n", tok[1]); exit(3); }
  for (int a = 0; a < 3; a++) { l->p[a] = atof(tok[2 + a]); l->m[a] = atof(tok[5 + a]); }
  for (int k = 8; k < n; k++) {
    if (!strncmp(tok[k], "fuel=", 5)) l->fuel = atoi(tok[k] + 5);
    else if (!strncmp(tok[k], "pushx=", 6)) l->pushX = atof(tok[k] + 6);
    else if (!strncmp(tok[k], "pushz=", 6)) l->pushZ = atof(tok[k] + 6);
    else if (!strncmp(tok[k], "seed=", 5)) l->seed = atol(tok[k] + 5);
  }
}
/* @ref Java: [EntityMinecart:37-78] [World:818-840] (no Lean model: linked directly) */
static void entInit(St *s) {
  for (int i = 0; i < NEL; i++) {
    EntLine *l = &ELINES[i];
    if (s->nent >= MAXENT) OVF(s);
    Ent *e = &s->ents[s->nent++]; memset(e, 0, sizeof *e);
    e->type = (uint8_t)l->type;
    if (l->type == 3) { e->width = 1.5f; e->height = 0.6f; } else { e->width = 0.98f; e->height = 0.7f; }   /* [EntityBoat:19-24] [EntityMinecart:37-42] */
    e->yOffset = e->height / 2.0f;
    setPosition(e, l->p[0], l->p[1] + (double)e->yOffset, l->p[2]);
    e->prev[0] = l->p[0]; e->prev[1] = l->p[1]; e->prev[2] = l->p[2];
    e->m[0] = l->m[0]; e->m[1] = l->m[1]; e->m[2] = l->m[2];
    e->fuel = l->fuel; e->pushX = l->pushX; e->pushZ = l->pushZ; e->rnd = jrSeed(l->seed);
    chunkAddEntity(s, e);
  }
}
/* @ref C-only [H]: raw hex bits of a double (trace format) */
static void hexd(double d, char *o) { uint64_t b; memcpy(&b, &d, 8); sprintf(o, "%llx", (unsigned long long)b); }
/* @ref C-only [H]: trace lines of entities (driver) */
static void entDump(St *s) {
  for (int i = 0; i < s->nent; i++) {
    const Ent *e = &s->ents[i]; char h[6][24];
    for (int a = 0; a < 3; a++) { hexd(e->p[a], h[a]); hexd(e->m[a], h[3 + a]); }
    uint32_t fd; memcpy(&fd, &e->fallDistance, 4);
    uint32_t yw; memcpy(&yw, &e->yaw, 4);
    printf("E %s %s %s %s %s %s %s %d %x yaw=%x %d", KIND[e->type], h[0], h[1], h[2], h[3], h[4], h[5], e->onGround, fd, yw, e->flip);
    if (e->type == 2) { hexd(e->pushX, h[0]); hexd(e->pushZ, h[1]); printf(" | fuel=%d push=%s,%s", e->fuel, h[0], h[1]); }
    printf("\n");
  }
}
