/* umvox.h: EXACT port of Minecraft 1.15.2's VoxelShape machinery used by entity collision (Core_entities, steps 1-2).
   Included by umengine.h after the block encoding, St, getBE and bsStr (the engine part at the end needs them).
   Doubles only, same operations in the same order as the Java; build with -ffp-contract=off (no FMA contraction) on
   an SSE2 target so every operation rounds like Java's double arithmetic. Checked bit-exactly against the real game
   by oracle/CollideCheck.java + tests/vox_test.c (tests/vox_check.sh).
   Java refs: [VoxelShape], [CubeVoxelShape], [ArrayVoxelShape], [Shapes], [BitSetDiscreteVoxelShape],
   [DiscreteVoxelShape], [IndirectMerger], [DiscreteCubeMerger], [NonOverlappingMerger], [IdenticalMerger],
   [OffsetDoubleList], [CubePointRange], [AABB], [Mth] (ai/Other_MC_version/src_1_15/net/minecraft/...).

   Representation (VS): kind EMPTY / CUBE (CubeVoxelShape: coords i / n, findIndex by floor) / ARRAY (ArrayVoxelShape:
   explicit coordinate lists, findIndex by binary search); n[a] = DiscreteVoxelShape size per axis; cpr[a] = the
   coordinate list object is a CubePointRange (decides DiscreteCubeMerger in later joins); block = the object is
   Shapes.block() (identity check in joinUnoptimized); cells as z-masks m[x * n[1] + y] (bit z), the BitSet index order
   (x * ySize + y) * zSize + z of BitSetDiscreteVoxelShape. Any shape with no full cell is normalised to EMPTY (Java
   only ever tests such shapes through isEmpty(), so this is behaviour-preserving). A VoxelShape moved by move() is an
   ArrayVoxelShape over OffsetDoubleLists: coords c + d (materialised, same doubles), cpr = 0. */
#ifndef UMVOX_H
#define UMVOX_H
#include <math.h>
#include <stdint.h>
#include <string.h>

#ifndef VS_MAXN
#define VS_MAXN 24          /* max cells per axis (the block table needs 10); larger joins -> VS_OVF status */
#endif
enum { VS_EMPTY, VS_CUBE, VS_ARRAY };
typedef struct {
  uint8_t kind, block, n[3], cpr[3];
  double c[3][VS_MAXN + 1];
  uint32_t m[VS_MAXN * VS_MAXN];
} VS;
#ifndef UM_AABB_DEFINED   /* umengine.h defines it before St (entities store their bounding box) */
#define UM_AABB_DEFINED
typedef struct { double lo[3], hi[3]; } AABB;   /* minX minY minZ / maxX maxY maxZ, axis 0 = x, 1 = y, 2 = z */
#endif
enum { VS_OK = 0, VS_OVF = -1 };
/* BooleanOp as truth table: bit (2 * first + second) */
enum { OP_OR = 0xE, OP_AND = 0x8, OP_ONLY_FIRST = 0x4, OP_ONLY_SECOND = 0x2 };
#define OPA(op, f, s) (((op) >> (2 * (f) + (s))) & 1)

static const VS VS_EMPTY_SHAPE = {VS_EMPTY, 0, {0, 0, 0}, {0, 0, 0}, {{0}, {0}, {0}}, {0}};   /* [Shapes:36-41] */

/* ------------------------------------------------------------------ Java arithmetic helpers */
/* Math.min / Math.max (double): NaN first, then the signed-zero rule, then <= / >= */
/* @ref C-only [H]: java.lang.Math.min(double, double): NaN first, then the signed-zero rule */
static inline double jmin(double a, double b) { if (a != a) return a; if (a == 0.0 && b == 0.0 && signbit(b)) return b; return a <= b ? a : b; }
/* @ref C-only [H]: java.lang.Math.max(double, double): NaN first, then the signed-zero rule */
static inline double jmax(double a, double b) { if (a != a) return a; if (a == 0.0 && b == 0.0 && signbit(a)) return b; return a >= b ? a : b; }
/* Mth.floor = (int)Math.floor [Mth:45-48] (Java's saturating cast; NaN -> 0) */
/* @ref Java: [Mth:45-48] (no Lean model: linked directly) */
static inline int jfloor(double v) { double f = floor(v); return f != f ? 0 : f >= 2147483647.0 ? 2147483647 : f <= -2147483648.0 ? (-2147483647 - 1) : (int)f; }
/* Math.round(double) (JDK 25 bit algorithm: floor(a + 1/2) exactly) */
/* @ref C-only [H]: java.lang.Math.round(double) (JDK bit algorithm) */
static inline int64_t jround(double a) {
  union { double d; int64_t l; } u = {a};
  int64_t bexp = (u.l & 0x7ff0000000000000LL) >> 52;
  int64_t shift = (52 - 1 + 1023) - bexp;   /* SIGNIFICAND_WIDTH - 2 + EXP_BIAS - biasedExp (width 53) */
  if ((shift & -64) == 0) {
    int64_t r = (u.l & 0x000fffffffffffffLL) | 0x0010000000000000LL;
    if (u.l < 0) r = -r;
    return ((r >> shift) + 1) >> 1;
  }
  if (a != a) return 0;
  if (a >= 9.2233720368547758e18) return INT64_MAX;
  if (a <= -9.2233720368547758e18) return INT64_MIN;
  return (int64_t)a;
}
/* @ref C-only [H]: integer min */
static inline int imin(int a, int b) { return a < b ? a : b; }
/* @ref C-only [H]: integer max */
static inline int imax(int a, int b) { return a > b ? a : b; }
/* @ref C-only [H]: integer gcd (index merger sizes) */
static int igcd(int a, int b) { while (b) { int t = a % b; a = b; b = t; } return a < 0 ? -a : a; }

/* ------------------------------------------------------------------ AABB [AABB] */
/* new AABB(...) sorts each axis with Math.min / Math.max [AABB:18-25] */
/* @ref Java: [AABB:18-25] (no Lean model: linked directly) */
static inline AABB aabb(double x0, double y0, double z0, double x1, double y1, double z1) {
  AABB b = {{jmin(x0, x1), jmin(y0, y1), jmin(z0, z1)}, {jmax(x0, x1), jmax(y0, y1), jmax(z0, z1)}}; return b; }
/* move [AABB:214-223] */
/* @ref Java: [AABB:214-223] (no Lean model: linked directly) */
static inline AABB aabbMove(const AABB *b, double dx, double dy, double dz) {
  return aabb(b->lo[0] + dx, b->lo[1] + dy, b->lo[2] + dz, b->hi[0] + dx, b->hi[1] + dy, b->hi[2] + dz); }
/* expandTowards [AABB:144-172] */
/* @ref Java: [AABB:144-172] (no Lean model: linked directly) */
static inline AABB aabbExpandTowards(const AABB *b, double xa, double ya, double za) {
  double lo[3] = {b->lo[0], b->lo[1], b->lo[2]}, hi[3] = {b->hi[0], b->hi[1], b->hi[2]}, d[3] = {xa, ya, za};
  for (int k = 0; k < 3; k++) { if (d[k] < 0.0) lo[k] += d[k]; else if (d[k] > 0.0) hi[k] += d[k]; }
  return aabb(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]); }
/* inflate [AABB:174-184] */
/* @ref Java: [AABB:174-184] (no Lean model: linked directly) */
static inline AABB aabbInflate(const AABB *b, double x, double y, double z) {
  return aabb(b->lo[0] - x, b->lo[1] - y, b->lo[2] - z, b->hi[0] + x, b->hi[1] + y, b->hi[2] + z); }
/* intersects [AABB:240-249] */
/* @ref Java: [AABB:240-249] (no Lean model: linked directly) */
static inline int aabbIntersects(const AABB *a, const AABB *b) {
  return a->lo[0] < b->hi[0] && a->hi[0] > b->lo[0] && a->lo[1] < b->hi[1] && a->hi[1] > b->lo[1] && a->lo[2] < b->hi[2] && a->hi[2] > b->lo[2]; }

/* ------------------------------------------------------------------ cells */
/* @ref C-only [H]: bit mask of z cells [lo, hi) */
static inline uint32_t vs_zrange(int lo, int hi) { return (uint32_t)(((1ull << hi) - 1) & ~((1ull << lo) - 1)); }
/* DiscreteVoxelShape.isFullWide [DiscreteVoxelShape:18-24] */
/* @ref Java: [DiscreteVoxelShape:18-24] (no Lean model: linked directly) */
static inline int vs_fullWide(const VS *s, int x, int y, int z) {
  if (x < 0 || y < 0 || z < 0 || x >= s->n[0] || y >= s->n[1] || z >= s->n[2]) return 0;
  return (s->m[x * s->n[1] + y] >> z) & 1;
}
/* @ref C-only [H]: Shapes.empty() as a VS value */
static inline void vs_setEmpty(VS *o) { o->kind = VS_EMPTY; o->block = 0; o->n[0] = o->n[1] = o->n[2] = 0; o->cpr[0] = o->cpr[1] = o->cpr[2] = 0;
  o->c[0][0] = o->c[1][0] = o->c[2][0] = 0.0; }
/* @ref C-only [H]: copies the used part of a VS */
static inline void vs_copy(VS *o, const VS *s) {   /* copies only the used part */
  if (o == s) return;
  if (s->kind == VS_EMPTY) { vs_setEmpty(o); return; }
  o->kind = s->kind; o->block = s->block;
  for (int a = 0; a < 3; a++) { o->n[a] = s->n[a]; o->cpr[a] = s->cpr[a]; memcpy(o->c[a], s->c[a], sizeof(double) * (s->n[a] + 1)); }
  memcpy(o->m, s->m, sizeof(uint32_t) * s->n[0] * s->n[1]);
}
/* @ref Java: [VoxelShape:57-59] (no Lean model: linked directly) */
static inline int vs_isEmpty(const VS *s) { return s->kind == VS_EMPTY; }
/* coordinate i of axis a, optionally through an OffsetDoubleList (off != NULL) [OffsetDoubleList:16-18] */
/* @ref Java: [OffsetDoubleList:16-18] (no Lean model: linked directly) */
static inline double vs_get(const VS *s, const double *off, int a, int i) { return off ? s->c[a][i] + off[a] : s->c[a][i]; }

/* findIndex: CubeVoxelShape [CubeVoxelShape:18-21] = Mth.floor(Mth.clamp(coord * size, -1, size)) (only unmoved cubes);
   otherwise VoxelShape.findIndex [VoxelShape:106-114] = Mth.binarySearch(0, size + 1, i -> coord < get(i)) - 1 [Mth:401-416] */
/* @ref Java: [CubeVoxelShape:18-21] [VoxelShape:106-114] [Mth:401-416] (no Lean model: linked directly) */
static inline int vs_findIndex(const VS *s, const double *off, int a, double coord) {
  int size = s->n[a];
  if (s->kind == VS_CUBE && !off) {
    double v = coord * size;
    v = v < -1.0 ? -1.0 : jmin(v, (double)size);   /* Mth.clamp [Mth:89-95] */
    return jfloor(v);
  }
  int from = 0, len = size + 1;
  while (len > 0) {
    int half = len / 2, mid = from + half;
    if (coord < vs_get(s, off, a, mid)) len = half; else { from = mid + 1; len -= half + 1; }
  }
  return from - 1;
}
/* firstFull / lastFull (tight bounds, = the BitSetDiscreteVoxelShape bounds fields) */
/* @ref C-only [H]: first full cell index along an axis (BitSetDiscreteVoxelShape bounds field xMin..) */
static int vs_firstFull(const VS *s, int a) {
  int best = s->n[a];
  for (int x = 0; x < s->n[0]; x++) for (int y = 0; y < s->n[1]; y++) {
    uint32_t mk = s->m[x * s->n[1] + y]; if (!mk) continue;
    int v = a == 0 ? x : a == 1 ? y : __builtin_ctz(mk); if (v < best) best = v; }
  return best;
}
/* @ref C-only [H]: last full cell index + 1 along an axis (bounds field xMax..) */
static int vs_lastFull(const VS *s, int a) {
  int best = 0;
  for (int x = 0; x < s->n[0]; x++) for (int y = 0; y < s->n[1]; y++) {
    uint32_t mk = s->m[x * s->n[1] + y]; if (!mk) continue;
    int v = (a == 0 ? x : a == 1 ? y : 31 - __builtin_clz(mk)) + 1; if (v > best) best = v; }
  return best;
}
/* VoxelShape.min / max (axis) [VoxelShape:31-34] */
/* @ref Java: [VoxelShape:26-29] (no Lean model: linked directly) */
static double vs_min(const VS *s, const double *off, int a) {
  if (s->kind == VS_EMPTY) return INFINITY;
  int i = vs_firstFull(s, a); return i >= s->n[a] ? INFINITY : vs_get(s, off, a, i); }
/* @ref Java: [VoxelShape:31-34] (no Lean model: linked directly) */
static double vs_max(const VS *s, const double *off, int a) {
  if (s->kind == VS_EMPTY) return -INFINITY;
  int i = vs_lastFull(s, a); return i <= 0 ? -INFINITY : vs_get(s, off, a, i); }

/* ------------------------------------------------------------------ collide [VoxelShape:184-186,188-273] */
/* any full cell with coordinate a on axis A and the other two in [b0, b1) x [c0, c1), B = A + 1, C = A + 2 (mod 3),
   i.e. the cells isFullWide(inverse, a, b, c) of collideX (AxisCycle.between(A, X).inverse() maps (a, b, c) to the
   axes (A, A + 1, A + 2)); the loop order of b, c does not matter (the first hit returns a value depending on a only) */
/* @ref C-only [H]: collideX cell test: any full cell in a slab of the moving box (AxisCycle mapping) */
static inline int vs_slab(const VS *s, int A, int a, int b0, int b1, int c0, int c1) {
  if (a < 0 || a >= s->n[A] || b0 >= b1 || c0 >= c1) return 0;
  int ny = s->n[1];
  if (A == 0) { uint32_t zm = vs_zrange(c0, c1); for (int y = b0; y < b1; y++) if (s->m[a * ny + y] & zm) return 1; return 0; }
  if (A == 1) { uint32_t zm = vs_zrange(b0, b1); for (int x = c0; x < c1; x++) if (s->m[x * ny + a] & zm) return 1; return 0; }
  for (int x = b0; x < b1; x++) for (int y = c0; y < c1; y++) if ((s->m[x * ny + y] >> a) & 1) return 1;
  return 0;
}
/* VoxelShape.collide(axis, moving, distance) = collideX(AxisCycle.between(axis, X), ...), on the shape moved by off
   (off = NULL: the shape itself; off != NULL: shape.move(off) = ArrayVoxelShape over OffsetDoubleLists) */
/* @ref Java: [VoxelShape:184-186,188-273] (no Lean model: linked directly) */
static double vs_collide(const VS *s, const double *off, int A, const AABB *mv, double distance) {
  if (s->kind == VS_EMPTY) return distance;
  if (fabs(distance) < 1.0E-7) return 0.0;
  int B = (A + 1) % 3, C = (A + 2) % 3;
  double maxA = mv->hi[A], minA = mv->lo[A];
  int aMin = vs_findIndex(s, off, A, minA + 1.0E-7);
  int aMax = vs_findIndex(s, off, A, maxA - 1.0E-7);
  int bMin = imax(0, vs_findIndex(s, off, B, mv->lo[B] + 1.0E-7));
  int bMax = imin(s->n[B], vs_findIndex(s, off, B, mv->hi[B] - 1.0E-7) + 1);
  int cMin = imax(0, vs_findIndex(s, off, C, mv->lo[C] + 1.0E-7));
  int cMax = imin(s->n[C], vs_findIndex(s, off, C, mv->hi[C] - 1.0E-7) + 1);
  int aSize = s->n[A];
  if (distance > 0.0) {
    for (int a = aMax + 1; a < aSize; a++)
      if (vs_slab(s, A, a, bMin, bMax, cMin, cMax)) {
        double nd = vs_get(s, off, A, a) - maxA;
        if (nd >= -1.0E-7) distance = jmin(distance, nd);
        return distance;
      }
  } else if (distance < 0.0) {
    for (int a = aMin - 1; a >= 0; a--)
      if (vs_slab(s, A, a, bMin, bMax, cMin, cMax)) {
        double nd = vs_get(s, off, A, a + 1) - minA;
        if (nd <= 1.0E-7) distance = jmax(distance, nd);
        return distance;
      }
  }
  return distance;
}
/* Shapes.collide(axis, moving, shapes, distance) [Shapes:273-285]; offs[i] = NULL or the move of shape i */
/* @ref Java: [Shapes:273-285] (no Lean model: linked directly) */
static double vs_collideList(const VS *const *shapes, const double *const *offs, int n, int A, const AABB *mv, double distance) {
  for (int i = 0; i < n; i++) {
    if (fabs(distance) < 1.0E-7) return 0.0;
    distance = vs_collide(shapes[i], offs ? offs[i] : 0, A, mv, distance);
  }
  return distance;
}

/* ------------------------------------------------------------------ construction */
/* VoxelShape.move [VoxelShape:61-70]: empty -> Shapes.empty(), else ArrayVoxelShape(shape, OffsetDoubleList x3) */
/* @ref Java: [VoxelShape:61-70] (no Lean model: linked directly) */
static void vs_move(const VS *s, double dx, double dy, double dz, VS *o) {
  if (s->kind == VS_EMPTY) { vs_setEmpty(o); return; }
  double d[3] = {dx, dy, dz};
  vs_copy(o, s);
  o->kind = VS_ARRAY; o->block = 0;
  for (int a = 0; a < 3; a++) { o->cpr[a] = 0; for (int i = 0; i <= o->n[a]; i++) o->c[a][i] = s->c[a][i] + d[a]; }
}
/* Shapes.findBits [Shapes:117-133] */
/* @ref Java: [Shapes:117-133] (no Lean model: linked directly) */
static int vs_findBits(double mn, double mx) {
  if (!(mn < -1.0E-7) && !(mx > 1.0000001)) {
    for (int bits = 0; bits <= 3; bits++) {
      double shMin = mn * (1 << bits), shMax = mx * (1 << bits);   /* 1.15: floor, unscaled tolerance */
      if (fabs(shMin - floor(shMin)) < 1.0E-7 && fabs(shMax - floor(shMax)) < 1.0E-7) return bits;
    }
  }
  return -1;
}
/* Shapes.box / Shapes.create [Shapes:51-55,57-115] (box's min <= max check: callers pass ordered bounds) */
/* @ref Java: [Shapes:51-55,57-115] (no Lean model: linked directly) */
static void vs_create(double x0, double y0, double z0, double x1, double y1, double z1, VS *o) {
  /* 1.15 has no "size < 1e-7 -> empty" check: a thin non-dyadic box is a one-cell ArrayVoxelShape */
  double lo[3] = {x0, y0, z0}, hi[3] = {x1, y1, z1};
  int bits[3] = {vs_findBits(x0, x1), vs_findBits(y0, y1), vs_findBits(z0, z1)};
  if (bits[0] < 0 || bits[1] < 0 || bits[2] < 0) {   /* ArrayVoxelShape(BLOCK.shape, DoubleArrayList {min, max}) */
    o->kind = VS_ARRAY; o->block = 0;
    for (int a = 0; a < 3; a++) { o->n[a] = 1; o->cpr[a] = 0; o->c[a][0] = lo[a]; o->c[a][1] = hi[a]; }
    o->m[0] = 1; return;
  }
  /* all bits 0: contains(0.5, 0.5, 0.5) ? Shapes.block() : empty(), the same as the cell fill below */
  o->kind = VS_CUBE; o->block = bits[0] == 0 && bits[1] == 0 && bits[2] == 0;
  int r0[3], r1[3];
  for (int a = 0; a < 3; a++) {
    int n = 1 << bits[a]; o->n[a] = (uint8_t)n; o->cpr[a] = 1;
    for (int i = 0; i <= n; i++) o->c[a][i] = (double)i / n;   /* CubePointRange.getDouble [CubePointRange:13-15] */
    r0[a] = (int)jround(lo[a] * n); r1[a] = (int)jround(hi[a] * n);
  }
  /* new BitSetDiscreteVoxelShape + setFull over [r0, r1) [Shapes:70-103]; no full cell -> isEmpty() */
  int any = 0;
  for (int x = 0; x < o->n[0]; x++) for (int y = 0; y < o->n[1]; y++) {
    uint32_t mk = 0;
    if (x >= r0[0] && x < r1[0] && y >= r0[1] && y < r1[1])
      for (int z = imax(0, r0[2]); z < imin(o->n[2], r1[2]); z++) mk |= 1u << z;
    o->m[x * o->n[1] + y] = mk; any |= mk != 0;
  }
  if (!any) vs_setEmpty(o);
}

/* coordinate list view (a DoubleList: values, size, is a CubePointRange) */
typedef struct { const double *v; int len, cpr; } VList;
/* @ref C-only [H]: coordinate list view of a VS axis (DoubleList: values, size, CubePointRange flag), moved by off */
static inline VList vs_list(const VS *s, const double *off, int a, double *buf) {
  VList L;
  L.len = s->n[a] + 1;
  if (!off) { L.v = s->c[a]; L.cpr = s->cpr[a]; return L; }
  for (int i = 0; i < L.len; i++) buf[i] = s->c[a][i] + off[a];
  L.v = buf; L.cpr = 0; return L;
}
/* IndexMerger as explicit tables: cells k < len - 1 map to (i1[k], i2[k]); coords c[0 .. len) = getList() */
#define VM_CAP (2 * VS_MAXN + 4)
typedef struct { int len, cpr, cube; int16_t i1[VM_CAP], i2[VM_CAP]; double c[VM_CAP]; } VMerge;
/* fastutil DoubleList.equals: same size and element-wise == */
/* @ref C-only [H]: fastutil DoubleList.equals: same size and element-wise == */
static int vl_equals(const VList *a, const VList *b) {
  if (a->len != b->len) return 0;
  for (int i = 0; i < a->len; i++) if (a->v[i] != b->v[i]) return 0;
  return 1;
}
/* Shapes.createIndexMerger [Shapes:449-470] and the five mergers' forMergedIndexes / getList */
/* @ref Java: [Shapes:449-470] (no Lean model: linked directly) */
static int vs_merger(long cost, const VList *f, const VList *s, int fom, int som, VMerge *o) {
  int fs = f->len - 1, ss = s->len - 1;
  o->cube = 0; o->cpr = 0;
  if (f->cpr && s->cpr) {
    long size = (long)fs * (ss / igcd(fs, ss));   /* Shapes.lcm [Shapes:135-137] */
    if (cost * size <= 256L) {                     /* DiscreteCubeMerger [DiscreteCubeMerger:12-37] */
      int g = igcd(fs, ss), fd = fs / g, sd = ss / g, L = (int)size;
      if (L + 1 > VM_CAP) return VS_OVF;
      o->len = L + 1; o->cpr = 1; o->cube = 1;
      for (int i = 0; i < L; i++) { o->i1[i] = (int16_t)(i / sd); o->i2[i] = (int16_t)(i / fd); }
      for (int i = 0; i <= L; i++) o->c[i] = (double)i / L;
      return VS_OK;
    }
  }
  if (f->v[fs] < s->v[0] - 1.0E-7 || s->v[ss] < f->v[0] - 1.0E-7) {   /* NonOverlappingMerger [NonOverlappingMerger:11-56] */
    int swap = !(f->v[fs] < s->v[0] - 1.0E-7);
    const VList *lo = swap ? s : f, *up = swap ? f : s;
    if (lo->len + up->len > VM_CAP) return VS_OVF;
    o->len = lo->len + up->len;
    for (int i = 0; i < lo->len; i++) o->c[i] = lo->v[i];
    for (int i = 0; i < up->len; i++) o->c[lo->len + i] = up->v[i];
    int k = 0;
    for (int i = 0; i < lo->len; i++, k++) { int a = i, b = -1; o->i1[k] = (int16_t)(swap ? b : a); o->i2[k] = (int16_t)(swap ? a : b); }
    for (int i = 0; i < up->len - 1; i++, k++) { int a = lo->len - 1, b = i; o->i1[k] = (int16_t)(swap ? b : a); o->i2[k] = (int16_t)(swap ? a : b); }
    return VS_OK;
  }
  if (fs == ss && vl_equals(f, s)) {                                   /* IdenticalMerger [IdenticalMerger:8-21] */
    if (f->len > VM_CAP) return VS_OVF;
    o->len = f->len; o->cpr = f->cpr;
    for (int i = 0; i < f->len; i++) o->c[i] = f->v[i];
    for (int i = 0; i < f->len - 1; i++) o->i1[i] = o->i2[i] = (int16_t)i;
    return VS_OK;
  }
  /* IndirectMerger, 1.15 constructor [IndirectMerger:12-56] (fom = var3 = op(true,false), som = var4 = op(false,true));
     unlike 26.3 it keeps points of a list outside the other list's range whenever the op can be true there */
  double lastValue = NAN;
  int fsz = f->len, ssz = s->len, ri = 0, fi = 0, si = 0;
  if (fsz + ssz > VM_CAP) return VS_OVF;
  for (;;) {
    int inF = fi < fsz, inS = si < ssz;
    if (!inF && !inS) {
      if (ri == 0) { o->c[0] = jmin(f->v[fsz - 1], s->v[ssz - 1]); ri = 1; }
      o->len = ri; break;
    }
    int choseFirst = inF && (!inS || f->v[fi] < s->v[si] + 1.0E-7);
    double next = choseFirst ? f->v[fi++] : s->v[si++];
    if (((fi != 0 && inF) || choseFirst || som) && ((si != 0 && inS) || !choseFirst || fom)) {
      if (!(lastValue >= next - 1.0E-7)) { o->i1[ri] = (int16_t)(fi - 1); o->i2[ri] = (int16_t)(si - 1); o->c[ri] = next; ri++; lastValue = next; }
      else if (ri > 0) { o->i1[ri - 1] = (int16_t)(fi - 1); o->i2[ri - 1] = (int16_t)(si - 1); }
    }
  }
  return VS_OK;
}
/* Shapes.joinUnoptimized [Shapes:151-202] + BitSetDiscreteVoxelShape.join [BitSetDiscreteVoxelShape:115-165].
   Identity (first == second) = same pointer or both Shapes.block(). offF / offS: the operands moved (or NULL). o may
   alias neither operand. */
/* @ref Java: [Shapes:151-202] [BitSetDiscreteVoxelShape:115-165] (no Lean model: linked directly) */
static int vs_joinUnoptimized(const VS *f, const double *offF, const VS *s, const double *offS, int op, VS *o) {
  if (!offF && !offS && (f == s || (f->block && s->block))) {
    if (OPA(op, 1, 1)) { if (offF) vs_move(f, offF[0], offF[1], offF[2], o); else vs_copy(o, f); } else vs_setEmpty(o);
    return VS_OK;
  }
  int fom = OPA(op, 1, 0), som = OPA(op, 0, 1);
  if (f->kind == VS_EMPTY) { if (som) { if (offS) vs_move(s, offS[0], offS[1], offS[2], o); else vs_copy(o, s); } else vs_setEmpty(o); return VS_OK; }
  if (s->kind == VS_EMPTY) { if (fom) { if (offF) vs_move(f, offF[0], offF[1], offF[2], o); else vs_copy(o, f); } else vs_setEmpty(o); return VS_OK; }
  double bf[VS_MAXN + 1], bs[VS_MAXN + 1];
  VMerge mg[3];
  long cost = 1;
  for (int a = 0; a < 3; a++) {
    VList lf = vs_list(f, offF, a, bf), ls = vs_list(s, offS, a, bs);
    if (vs_merger(cost, &lf, &ls, fom, som, &mg[a])) return VS_OVF;
    if (mg[a].len - 1 > VS_MAXN) return VS_OVF;
    cost *= mg[a].len - 1;   /* cost of y = xs - 1, of z = (xs - 1) * (ys - 1) */
  }
  int any = 0;
  for (int a = 0; a < 3; a++) o->n[a] = (uint8_t)(mg[a].len - 1);
  for (int xr = 0; xr < o->n[0]; xr++) for (int yr = 0; yr < o->n[1]; yr++) {
    uint32_t mk = 0;
    for (int zr = 0; zr < o->n[2]; zr++)
      if (OPA(op, vs_fullWide(f, mg[0].i1[xr], mg[1].i1[yr], mg[2].i1[zr]), vs_fullWide(s, mg[0].i2[xr], mg[1].i2[yr], mg[2].i2[zr]))) mk |= 1u << zr;
    o->m[xr * o->n[1] + yr] = mk; any |= mk != 0;
  }
  if (!any) { vs_setEmpty(o); return VS_OK; }
  o->kind = mg[0].cube && mg[1].cube && mg[2].cube ? VS_CUBE : VS_ARRAY; o->block = 0;
  for (int a = 0; a < 3; a++) { o->cpr[a] = (uint8_t)mg[a].cpr; memcpy(o->c[a], mg[a].c, sizeof(double) * mg[a].len); }
  return VS_OK;
}
#define VS_MAXBOX 256
/* VoxelShape.toAabbs [VoxelShape:100-104]: forAllBoxes (BitSetDiscreteVoxelShape.forAllBoxes, mergeNeighbors) of an unmoved shape */
/* @ref Java: [VoxelShape:100-104] (no Lean model: linked directly) */
static int vs_toAabbs(const VS *s, AABB *o, int max) {
  int nx = s->n[0], ny = s->n[1], nz = s->n[2], k = 0;
  if (s->kind == VS_EMPTY) return 0;
  uint32_t w[VS_MAXN * VS_MAXN];
  memcpy(w, s->m, sizeof(uint32_t) * nx * ny);
#define W_FULL(x, y, z) ((x) >= 0 && (y) >= 0 && (x) < nx && (y) < ny && (z) < nz && ((w[(x) * ny + (y)] >> (z)) & 1))
#define W_STRIP(z0, z1, x, y) ((x) >= 0 && (y) >= 0 && (x) < nx && (y) < ny && (w[(x) * ny + (y)] & vs_zrange(z0, z1)) == vs_zrange(z0, z1))
#define W_CLEAR(z0, z1, x, y) (w[(x) * ny + (y)] &= ~vs_zrange(z0, z1))
  /* 1.15 DiscreteVoxelShape.forAllBoxes [DiscreteVoxelShape:104-185]: x outer, y inner; merge strip in -x/+x, then rows in -y/+y */
  for (int x = 0; x <= nx; x++) for (int y = 0; y <= ny; y++) {
    int lastStartZ = -1;
    for (int z = 0; z <= nz; z++) {
      if (W_FULL(x, y, z)) { if (lastStartZ == -1) lastStartZ = z; }
      else if (lastStartZ != -1) {
        int minX = x, maxX = x, minY = y, maxY = y;
        W_CLEAR(lastStartZ, z, x, y);
        while (W_STRIP(lastStartZ, z, minX - 1, y)) { W_CLEAR(lastStartZ, z, minX - 1, y); minX--; }
        while (W_STRIP(lastStartZ, z, maxX + 1, y)) { W_CLEAR(lastStartZ, z, maxX + 1, y); maxX++; }
        for (;;) {
          int full = 1;
          for (int cx = minX; cx < maxX + 1; cx++) if (!W_STRIP(lastStartZ, z, cx, minY - 1)) { full = 0; break; }
          if (!full) break;
          for (int cx = minX; cx <= maxX; cx++) W_CLEAR(lastStartZ, z, cx, minY - 1);
          minY--;
        }
        for (;;) {
          int full = 1;
          for (int cx = minX; cx < maxX + 1; cx++) if (!W_STRIP(lastStartZ, z, cx, maxY + 1)) { full = 0; break; }
          if (!full) break;
          for (int cx = minX; cx <= maxX; cx++) W_CLEAR(lastStartZ, z, cx, maxY + 1);
          maxY++;
        }
        if (k >= max) return -1;
        o[k++] = aabb(s->c[0][minX], s->c[1][minY], s->c[2][lastStartZ], s->c[0][maxX + 1], s->c[1][maxY + 1], s->c[2][z]);
        lastStartZ = -1;
      }
    }
  }
#undef W_FULL
#undef W_STRIP
#undef W_CLEAR
  return k;
}
/* VoxelShape.optimize [VoxelShape:72-80]: fold Shapes.joinUnoptimized(result, Shapes.box(box), OR) over forAllBoxes
   (1.15 order, = vs_toAabbs). o may not alias s. */
/* @ref Java: [VoxelShape:72-80] [DiscreteVoxelShape:104-211] (no Lean model: linked directly) */
static int vs_optimize(const VS *s, VS *o) {
  vs_setEmpty(o);
  AABB bxs[VS_MAXBOX]; int nb = vs_toAabbs(s, bxs, VS_MAXBOX);
  if (nb < 0) return VS_OVF;
  VS bx, t, *cur = o, *nxt = &t;
  for (int i = 0; i < nb; i++) {
    vs_create(bxs[i].lo[0], bxs[i].lo[1], bxs[i].lo[2], bxs[i].hi[0], bxs[i].hi[1], bxs[i].hi[2], &bx);
    if (vs_joinUnoptimized(cur, 0, &bx, 0, OP_OR, nxt)) return VS_OVF;
    VS *tp = cur; cur = nxt; nxt = tp;
  }
  if (cur != o) vs_copy(o, cur);
  return VS_OK;
}
/* Shapes.join(first, second, op) = joinUnoptimized(...).optimize() [Shapes:147-149]; Shapes.or = join(OR) [Shapes:139-141] */
/* @ref Java: [Shapes:147-149] [Shapes:139-141] (no Lean model: linked directly) */
static int vs_join(const VS *f, const double *offF, const VS *s, const double *offS, int op, VS *o) {
  VS t;
  if (vs_joinUnoptimized(f, offF, s, offS, op, &t)) return VS_OVF;
  return vs_optimize(&t, o);
}
/* @ref Java: [Shapes:139-141] (no Lean model: linked directly) */
static int vs_or(const VS *f, const VS *s, VS *o) { return vs_join(f, 0, s, 0, OP_OR, o); }
/* Shapes.joinIsNotEmpty(first, second, op) [Shapes:204-259] (BlockCollisions: moved block shape AND entity box) */
/* @ref Java: [Shapes:204-259] (no Lean model: linked directly) */
static int vs_joinIsNotEmpty(const VS *f, const double *offF, const VS *s, const double *offS, int op) {
  int fe = f->kind == VS_EMPTY, se = s->kind == VS_EMPTY;
  if (fe || se) return OPA(op, !fe, !se);
  if (!offF && !offS && f == s) return OPA(op, 1, 1);
  int fom = OPA(op, 1, 0), som = OPA(op, 0, 1);
  for (int a = 0; a < 3; a++) {   /* AxisCycle.AXIS_VALUES = X, Y, Z */
    if (vs_max(f, offF, a) < vs_min(s, offS, a) - 1.0E-7) return fom || som;
    if (vs_max(s, offS, a) < vs_min(f, offF, a) - 1.0E-7) return fom || som;
  }
  double bf[VS_MAXN + 1], bs[VS_MAXN + 1];
  VMerge mg[3]; long cost = 1;
  for (int a = 0; a < 3; a++) {
    VList lf = vs_list(f, offF, a, bf), ls = vs_list(s, offS, a, bs);
    if (vs_merger(cost, &lf, &ls, fom, som, &mg[a])) return VS_OVF;
    cost *= mg[a].len - 1;
  }
  for (int xr = 0; xr < mg[0].len - 1; xr++) for (int yr = 0; yr < mg[1].len - 1; yr++) for (int zr = 0; zr < mg[2].len - 1; zr++)
    if (OPA(op, vs_fullWide(f, mg[0].i1[xr], mg[1].i1[yr], mg[2].i1[zr]), vs_fullWide(s, mg[0].i2[xr], mg[1].i2[yr], mg[2].i2[zr]))) return 1;
  return 0;
}

/* ------------------------------------------------------------------ block shape table (generated from the game) */
#include "blockshapes115.h"
#ifdef UMENGINE_H
/* BS -> BSH_KEYS index, built once from every BS the constructors can produce (via bsStr); open addressing */
#define VSH_CAP 2048
static struct { BS k; int16_t id; } VSH[VSH_CAP];
static int VSH_INIT;
/* @ref C-only [H]: shape-table hash insert (BS -> table index) */
static void vsh_add(BS b) {
  char str[128]; bsStr(b, str);
  int id = -1;
  for (int i = 0; i < BSH_NKEYS; i++) if (!strcmp(BSH_KEYS[i].k, str)) { id = i; break; }
  if (id < 0) return;   /* not a state of the game (e.g. powered_rail[shape=north_east]) */
  uint32_t h = (b * 2654435761u) & (VSH_CAP - 1);
  while (VSH[h].id >= 0) { if (VSH[h].k == b) return; h = (h + 1) & (VSH_CAP - 1); }
  VSH[h].k = b; VSH[h].id = (int16_t)id;
}
/* @ref C-only [H]: builds the BS -> shape-table hash from every state the constructors produce, matched by bsStr */
static void vsh_init(void) {
  for (int i = 0; i < VSH_CAP; i++) VSH[i].id = -1;
  static const int SIMPLE[] = {T_AIR, T_SAND, T_GLASS, T_RSB, T_SLIME, T_HONEY, T_FSAND, T_TNT, T_OBSID, T_CORAL};
  for (int d = 1; d <= 7; d++) for (int b = 0; b < 2; b++) vsh_add(LEAVES(d, b));   /* Core_tnt */
  for (unsigned i = 0; i < sizeof SIMPLE / sizeof *SIMPLE; i++) vsh_add((BS)SIMPLE[i]);
  for (int f = 0; f < 6; f++) {
    vsh_add(mk(T_TERRA, f, 0, 0, 0)); vsh_add(ANVIL(f));
    for (int b = 0; b < 2; b++) {
      vsh_add(OBS(f, b));
      for (int c = 0; c < 2; c++) {
        vsh_add(PISTON(b, f, c)); vsh_add(HEAD(b, f, c));
        for (int d = 0; d < 2; d++) { vsh_add(TRAP(f, b, c, d)); vsh_add(GATE(f, b, c, d)); }
      }
    }
  }
  for (int b = 0; b < 2; b++) vsh_add(LAMP(b));
  for (int i = 0; i < 5; i++) for (int k = 0; k < 25; k++) for (int b = 0; b < 2; b++) vsh_add(NOTE(i, k, b));
  for (int t = 0; t < 3; t++) vsh_add(SLAB(t));
  for (int up = 0; up < 2; up++) for (int x = 0; x < 16; x++) vsh_add(WALL(up, x & 1, x >> 1 & 1, x >> 2 & 1, x >> 3 & 1));
  static const int RT[4] = {T_RAIL, T_PRAIL, T_ARAIL, T_DRAIL};
  for (int r = 0; r < 4; r++) for (int sh = 0; sh < 10; sh++) for (int b = 0; b < (RT[r] == T_RAIL ? 1 : 2); b++) vsh_add(RAILB(RT[r], sh, b));
  VSH_INIT = 1;
}
/* BSH_KEYS index of a state, -1 if it is not in the table */
/* @ref C-only [H]: BSH_KEYS index of a state (-1 if not in the table) */
static inline int vsh_find(BS b) {
  if (!VSH_INIT) vsh_init();
  uint32_t h = (b * 2654435761u) & (VSH_CAP - 1);
  while (VSH[h].id >= 0) { if (VSH[h].k == b) return VSH[h].id; h = (h + 1) & (VSH_CAP - 1); }
  return -1;
}
/* state.getCollisionShape(EmptyBlockGetter, pos, CollisionContext.empty()) of a non-moving_piston state (NULL: unknown) */
static inline const VS *vs_stateShape(BS b) { int i = vsh_find(b); return i < 0 ? 0 : &BSH_SHAPES[BSH_KEYS[i].col]; }
/* state.getBlockSupportShape (differs from the collision shape for the closed fence gate) */
static inline const VS *vs_supportShape(BS b) { int i = vsh_find(b); return i < 0 ? 0 : &BSH_SHAPES[BSH_KEYS[i].sup]; }

static const int8_t VS_STEP[6][3] = {{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};   /* Direction step */
/* PistonMovingBlockEntity.getCollisionShape [PistonMovingBlockEntity:341-373] from the BE's fields (progress in halves):
   pistonHeadShape = extended piston shape for a retracting source piston, else empty; NOCLIP (noclip = the direction set
   during moveCollidedEntities, -1 = null) returns it alone while progress < 1; otherwise Shapes.or(pistonHeadShape,
   state.getCollisionShape().move(step * extendedProgress)) with state = PISTON_HEAD[facing, short] for the source,
   the moved state otherwise; extendedProgress = extending ? progress - 1 : 1 - progress (float) [:104-106] */
/* @ref Java: [PistonMovingBlockEntity:341-373] (no Lean model: linked directly) */
static int vs_movingShape(BS moved, int dir, int extending, int source, int progressHalves, int noclip, VS *o) {
  const VS *hs = &VS_EMPTY_SHAPE;
  if (!extending && source && TY(moved) == T_PISTON) { hs = vs_stateShape(PISTON(B2(moved), FA(moved), 1)); if (!hs) return VS_OVF; }
  float progress = (float)progressHalves * 0.5f;
  int movement = extending ? dir : (dir ^ 1);   /* getMovementDirection [PistonMovingBlockEntity:195-197] */
  if ((double)progress < 1.0 && noclip == movement) { vs_copy(o, hs); return VS_OK; }
  BS st = source ? HEAD(0, dir, !extending) : moved;
  const VS *ms = vs_stateShape(st);
  if (!ms) return VS_OVF;
  float ep = extending ? progress - 1.0f : 1.0f - progress;
  float fx = (float)VS_STEP[dir][0] * ep, fy = (float)VS_STEP[dir][1] * ep, fz = (float)VS_STEP[dir][2] * ep;
  VS mv;
  vs_move(ms, (double)fx, (double)fy, (double)fz, &mv);
  return vs_or(hs, &mv, o);
}
/* BlockState.getCollisionShape(level, pos) as the engine sees it (CollisionContext.empty()); moving_piston reads its
   block entity via getBE (none -> empty, [MovingPistonBlock:105-108]); the result is either a table shape or *tmp */
static const VS *vs_blockCollision(St *s, Pos p, BS st, int noclip, VS *tmp) {
  if (TY(st) != T_MOVING) { const VS *v = vs_stateShape(st); if (!v) OVF(s); return v; }
  int id = getBE(s, p);
  if (id < 0) return &VS_EMPTY_SHAPE;
  BE *be = &s->bes[id];
  if (vs_movingShape(be->moved, be->dir, be->extending, be->source, be->progress, noclip, tmp)) OVF(s);
  return tmp;
}
#endif /* UMENGINE_H */
#endif /* UMVOX_H */
