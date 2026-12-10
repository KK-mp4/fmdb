/* umvox.h: EXACT port of Minecraft 26.3's VoxelShape machinery used by entity collision (Core_entities, steps 1-2).
   Included by umengine.h after the block encoding, St, getBE and bsStr (the engine part at the end needs them).
   Doubles only, same operations in the same order as the Java; build with -ffp-contract=off (no FMA contraction) on
   an SSE2 target so every operation rounds like Java's double arithmetic. Checked bit-exactly against the real game
   by oracle/CollideCheck.java + tests/vox_test.c (tests/vox_check.sh).
   Java refs: [VoxelShape], [CubeVoxelShape], [ArrayVoxelShape], [Shapes], [BitSetDiscreteVoxelShape],
   [DiscreteVoxelShape], [IndirectMerger], [DiscreteCubeMerger], [NonOverlappingMerger], [IdenticalMerger],
   [OffsetDoubleList], [CubePointRange], [AABB], [Mth] (ai/src/net/minecraft/...); line numbers in SPEC.md.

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

static const VS VS_EMPTY_SHAPE = {VS_EMPTY, 0, {0, 0, 0}, {0, 0, 0}, {{0}, {0}, {0}}, {0}};   /* [Shapes:37-42] */

/* ------------------------------------------------------------------ Java arithmetic helpers */
/* Math.min / Math.max (double): NaN first, then the signed-zero rule, then <= / >= */
/* @ref C-only [H]: java.lang.Math.min(double, double): NaN first, then the signed-zero rule */
static inline double jmin(double a, double b) { if (a != a) return a; if (a == 0.0 && b == 0.0 && signbit(b)) return b; return a <= b ? a : b; }
/* @ref C-only [H]: java.lang.Math.max(double, double): NaN first, then the signed-zero rule */
static inline double jmax(double a, double b) { if (a != a) return a; if (a == 0.0 && b == 0.0 && signbit(a)) return b; return a >= b ? a : b; }
/* Mth.floor = (int)Math.floor [Mth:66-68] (Java's saturating cast; NaN -> 0) */
/* @ref Java: [Mth:66-68] (no Lean model: linked directly) */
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
/* new AABB(...) sorts each axis with Math.min / Math.max [AABB:22-29] */
/* @ref Java: [AABB:22-29] (no Lean model: linked directly) */
static inline AABB aabb(double x0, double y0, double z0, double x1, double y1, double z1) {
  AABB b = {{jmin(x0, x1), jmin(y0, y1), jmin(z0, z1)}, {jmax(x0, x1), jmax(y0, y1), jmax(z0, z1)}}; return b; }
/* move [AABB:223-225] */
/* @ref Java: [AABB:223-225] (no Lean model: linked directly) */
static inline AABB aabbMove(const AABB *b, double dx, double dy, double dz) {
  return aabb(b->lo[0] + dx, b->lo[1] + dy, b->lo[2] + dz, b->hi[0] + dx, b->hi[1] + dy, b->hi[2] + dz); }
/* expandTowards [AABB:161-187] */
/* @ref Java: [AABB:161-187] (no Lean model: linked directly) */
static inline AABB aabbExpandTowards(const AABB *b, double xa, double ya, double za) {
  double lo[3] = {b->lo[0], b->lo[1], b->lo[2]}, hi[3] = {b->hi[0], b->hi[1], b->hi[2]}, d[3] = {xa, ya, za};
  for (int k = 0; k < 3; k++) { if (d[k] < 0.0) lo[k] += d[k]; else if (d[k] > 0.0) hi[k] += d[k]; }
  return aabb(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]); }
/* inflate [AABB:189-197] */
/* @ref Java: [AABB:189-197] (no Lean model: linked directly) */
static inline AABB aabbInflate(const AABB *b, double x, double y, double z) {
  return aabb(b->lo[0] - x, b->lo[1] - y, b->lo[2] - z, b->hi[0] + x, b->hi[1] + y, b->hi[2] + z); }
/* intersects [AABB:245-247] */
/* @ref Java: [AABB:245-247] (no Lean model: linked directly) */
static inline int aabbIntersects(const AABB *a, const AABB *b) {
  return a->lo[0] < b->hi[0] && a->hi[0] > b->lo[0] && a->lo[1] < b->hi[1] && a->hi[1] > b->lo[1] && a->lo[2] < b->hi[2] && a->hi[2] > b->lo[2]; }

/* ------------------------------------------------------------------ cells */
/* @ref C-only [H]: bit mask of z cells [lo, hi) */
static inline uint32_t vs_zrange(int lo, int hi) { return (uint32_t)(((1ull << hi) - 1) & ~((1ull << lo) - 1)); }
/* DiscreteVoxelShape.isFullWide [DiscreteVoxelShape:69-75] */
/* @ref Java: [DiscreteVoxelShape:69-75] (no Lean model: linked directly) */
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
/* @ref Java: [VoxelShape:73-75] (no Lean model: linked directly) */
static inline int vs_isEmpty(const VS *s) { return s->kind == VS_EMPTY; }
/* coordinate i of axis a, optionally through an OffsetDoubleList (off != NULL) [OffsetDoubleList:14-16] */
/* @ref Java: [OffsetDoubleList:14-16] (no Lean model: linked directly) */
static inline double vs_get(const VS *s, const double *off, int a, int i) { return off ? s->c[a][i] + off[a] : s->c[a][i]; }

/* findIndex: CubeVoxelShape [CubeVoxelShape:17-21] = Mth.floor(Mth.clamp(coord * size, -1, size)) (only unmoved cubes);
   otherwise VoxelShape.findIndex [VoxelShape:154-156] = Mth.binarySearch(0, size + 1, i -> coord < get(i)) - 1 [Mth:524-539] */
/* @ref Java: [CubeVoxelShape:17-21] [VoxelShape:154-156] [Mth:524-539] (no Lean model: linked directly) */
static inline int vs_findIndex(const VS *s, const double *off, int a, double coord) {
  int size = s->n[a];
  if (s->kind == VS_CUBE && !off) {
    double v = coord * size;
    v = v < -1.0 ? -1.0 : jmin(v, (double)size);   /* Mth.clamp [Mth:106-108] */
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
/* VoxelShape.min / max (axis) [VoxelShape:29-37] */
/* @ref Java: [VoxelShape:29-37] (no Lean model: linked directly) */
static double vs_min(const VS *s, const double *off, int a) {
  if (s->kind == VS_EMPTY) return INFINITY;
  int i = vs_firstFull(s, a); return i >= s->n[a] ? INFINITY : vs_get(s, off, a, i); }
/* @ref Java: [VoxelShape:29-37] (no Lean model: linked directly) */
static double vs_max(const VS *s, const double *off, int a) {
  if (s->kind == VS_EMPTY) return -INFINITY;
  int i = vs_lastFull(s, a); return i <= 0 ? -INFINITY : vs_get(s, off, a, i); }

/* ------------------------------------------------------------------ collide [VoxelShape:247-306] */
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
/* @ref Java: [VoxelShape:247-306] (no Lean model: linked directly) */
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
/* Shapes.collide(axis, moving, shapes, distance) [Shapes:232-242]; offs[i] = NULL or the move of shape i */
/* @ref Java: [Shapes:232-242] (no Lean model: linked directly) */
static double vs_collideList(const VS *const *shapes, const double *const *offs, int n, int A, const AABB *mv, double distance) {
  for (int i = 0; i < n; i++) {
    if (fabs(distance) < 1.0E-7) return 0.0;
    distance = vs_collide(shapes[i], offs ? offs[i] : 0, A, mv, distance);
  }
  return distance;
}

/* ------------------------------------------------------------------ construction */
/* VoxelShape.move [VoxelShape:85-94]: empty -> Shapes.empty(), else ArrayVoxelShape(shape, OffsetDoubleList x3) */
/* @ref Java: [VoxelShape:85-94] (no Lean model: linked directly) */
static void vs_move(const VS *s, double dx, double dy, double dz, VS *o) {
  if (s->kind == VS_EMPTY) { vs_setEmpty(o); return; }
  double d[3] = {dx, dy, dz};
  vs_copy(o, s);
  o->kind = VS_ARRAY; o->block = 0;
  for (int a = 0; a < 3; a++) { o->cpr[a] = 0; for (int i = 0; i <= o->n[a]; i++) o->c[a][i] = s->c[a][i] + d[a]; }
}
/* Shapes.findBits [Shapes:102-120] */
/* @ref Java: [Shapes:102-120] (no Lean model: linked directly) */
static int vs_findBits(double mn, double mx) {
  if (!(mn < -1.0E-7) && !(mx > 1.0000001)) {
    for (int bits = 0; bits <= 3; bits++) {
      int iv = 1 << bits;
      double shMin = mn * iv, shMax = mx * iv;
      int foundMin = fabs(shMin - (double)jround(shMin)) < 1.0E-7 * iv;
      int foundMax = fabs(shMax - (double)jround(shMax)) < 1.0E-7 * iv;
      if (foundMin && foundMax) return bits;
    }
  }
  return -1;
}
/* Shapes.box / Shapes.create [Shapes:52-96] (box's min <= max check: callers pass ordered bounds) */
/* @ref Java: [Shapes:52-96] (no Lean model: linked directly) */
static void vs_create(double x0, double y0, double z0, double x1, double y1, double z1, VS *o) {
  if (!(x1 - x0 < 1.0E-7) && !(y1 - y0 < 1.0E-7) && !(z1 - z0 < 1.0E-7)) {
    double lo[3] = {x0, y0, z0}, hi[3] = {x1, y1, z1};
    int bits[3] = {vs_findBits(x0, x1), vs_findBits(y0, y1), vs_findBits(z0, z1)};
    if (bits[0] < 0 || bits[1] < 0 || bits[2] < 0) {   /* ArrayVoxelShape(BLOCK.shape, DoubleArrayList {min, max}) */
      o->kind = VS_ARRAY; o->block = 0;
      for (int a = 0; a < 3; a++) { o->n[a] = 1; o->cpr[a] = 0; o->c[a][0] = lo[a]; o->c[a][1] = hi[a]; }
      o->m[0] = 1; return;
    }
    o->kind = VS_CUBE; o->block = bits[0] == 0 && bits[1] == 0 && bits[2] == 0;   /* Shapes.block() */
    int r0[3], r1[3];
    for (int a = 0; a < 3; a++) {
      int n = 1 << bits[a]; o->n[a] = (uint8_t)n; o->cpr[a] = 1;
      for (int i = 0; i <= n; i++) o->c[a][i] = (double)i / n;   /* CubePointRange.getDouble [CubePointRange:15-17] */
      r0[a] = (int)jround(lo[a] * n); r1[a] = (int)jround(hi[a] * n);
    }
    /* BitSetDiscreteVoxelShape.withFilledBounds [BitSetDiscreteVoxelShape:23-43] */
    int any = 0;
    for (int x = 0; x < o->n[0]; x++) for (int y = 0; y < o->n[1]; y++) {
      uint32_t mk = 0;
      if (x >= r0[0] && x < r1[0] && y >= r0[1] && y < r1[1])
        for (int z = imax(0, r0[2]); z < imin(o->n[2], r1[2]); z++) mk |= 1u << z;
      o->m[x * o->n[1] + y] = mk; any |= mk != 0;
    }
    if (!any) vs_setEmpty(o);
    return;
  }
  vs_setEmpty(o);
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
/* Shapes.createIndexMerger [Shapes:295-317] and the five mergers' forMergedIndexes / getList */
/* @ref Java: [Shapes:295-317] (no Lean model: linked directly) */
static int vs_merger(long cost, const VList *f, const VList *s, int fom, int som, VMerge *o) {
  int fs = f->len - 1, ss = s->len - 1;
  o->cube = 0; o->cpr = 0;
  if (f->cpr && s->cpr) {
    long size = (long)fs * (ss / igcd(fs, ss));   /* Shapes.lcm [Shapes:122-125] */
    if (cost * size <= 256L) {                     /* DiscreteCubeMerger [DiscreteCubeMerger:12-29] */
      int g = igcd(fs, ss), fd = fs / g, sd = ss / g, L = (int)size;
      if (L + 1 > VM_CAP) return VS_OVF;
      o->len = L + 1; o->cpr = 1; o->cube = 1;
      for (int i = 0; i < L; i++) { o->i1[i] = (int16_t)(i / sd); o->i2[i] = (int16_t)(i / fd); }
      for (int i = 0; i <= L; i++) o->c[i] = (double)i / L;
      return VS_OK;
    }
  }
  if (f->v[fs] < s->v[0] - 1.0E-7 || s->v[ss] < f->v[0] - 1.0E-7) {   /* NonOverlappingMerger [NonOverlappingMerger:9-56] */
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
  if (fs == ss && vl_equals(f, s)) {                                   /* IdenticalMerger [IdenticalMerger:9-33] */
    if (f->len > VM_CAP) return VS_OVF;
    o->len = f->len; o->cpr = f->cpr;
    for (int i = 0; i < f->len; i++) o->c[i] = f->v[i];
    for (int i = 0; i < f->len - 1; i++) o->i1[i] = o->i2[i] = (int16_t)i;
    return VS_OK;
  }
  /* IndirectMerger [IndirectMerger:14-62] */
  double lastValue = NAN;
  int fsz = f->len, ssz = s->len, ri = 0, fi = 0, si = 0;
  int canSkipFirst = !fom, canSkipSecond = !som;
  if (fsz + ssz > VM_CAP) return VS_OVF;
  for (;;) {
    int outF = fi >= fsz, outS = si >= ssz;
    if (outF && outS) { o->len = ri > 1 ? ri : 1; break; }
    int choseFirst = !outF && (outS || f->v[fi] < s->v[si] + 1.0E-7);
    if (choseFirst) { fi++; if (canSkipFirst && (si == 0 || outS)) continue; }
    else { si++; if (canSkipSecond && (fi == 0 || outF)) continue; }
    int cf = fi - 1, cs = si - 1;
    double next = choseFirst ? f->v[cf] : s->v[cs];
    if (!(lastValue >= next - 1.0E-7)) { o->i1[ri] = (int16_t)cf; o->i2[ri] = (int16_t)cs; o->c[ri] = next; ri++; lastValue = next; }
    else { o->i1[ri - 1] = (int16_t)cf; o->i2[ri - 1] = (int16_t)cs; }
  }
  if (o->len <= 1) { o->len = 1; o->c[0] = 0.0; }   /* getList: EMPTY {0.0} */
  return VS_OK;
}
/* Shapes.joinUnoptimized [Shapes:139-173] + BitSetDiscreteVoxelShape.join [BitSetDiscreteVoxelShape:112-158].
   Identity (first == second) = same pointer or both Shapes.block(). offF / offS: the operands moved (or NULL). o may
   alias neither operand. */
/* @ref Java: [Shapes:139-173] [BitSetDiscreteVoxelShape:112-158] (no Lean model: linked directly) */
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
/* VoxelShape.optimize [VoxelShape:96-100]: fold Shapes.joinUnoptimized(result, Shapes.box(box), OR) over forAllBoxes
   (mergeNeighbors = true) [BitSetDiscreteVoxelShape:160-200, VoxelShape:117-128]. o may not alias s. */
/* @ref Java: [VoxelShape:96-100] [BitSetDiscreteVoxelShape:160-200] (no Lean model: linked directly) */
static int vs_optimize(const VS *s, VS *o) {
  vs_setEmpty(o);
  if (s->kind == VS_EMPTY) return VS_OK;
  int nx = s->n[0], ny = s->n[1], nz = s->n[2];
  uint32_t w[VS_MAXN * VS_MAXN];
  memcpy(w, s->m, sizeof(uint32_t) * nx * ny);
  VS bx, t;
  VS *cur = o, *nxt = &t;
#define W_FULL(x, y, z) ((x) < nx && (y) < ny && (z) < nz && ((w[(x) * ny + (y)] >> (z)) & 1))
#define W_STRIP(z0, z1, x, y) ((x) < nx && (y) < ny && (w[(x) * ny + (y)] & vs_zrange(z0, z1)) == vs_zrange(z0, z1))
#define W_CLEAR(z0, z1, x, y) (w[(x) * ny + (y)] &= ~vs_zrange(z0, z1))
  for (int y = 0; y < ny; y++) for (int x = 0; x < nx; x++) {
    int lastStartZ = -1;
    for (int z = 0; z <= nz; z++) {
      if (W_FULL(x, y, z)) { if (lastStartZ == -1) lastStartZ = z; }
      else if (lastStartZ != -1) {
        int endX = x, endY = y;
        W_CLEAR(lastStartZ, z, x, y);
        while (W_STRIP(lastStartZ, z, endX + 1, y)) { W_CLEAR(lastStartZ, z, endX + 1, y); endX++; }
        for (;;) {   /* isXZRectangleFull(x, endX + 1, lastStartZ, z, endY + 1) */
          int full = 1;
          for (int cx = x; cx < endX + 1; cx++) if (!W_STRIP(lastStartZ, z, cx, endY + 1)) { full = 0; break; }
          if (!full) break;
          for (int cx = x; cx <= endX; cx++) W_CLEAR(lastStartZ, z, cx, endY + 1);
          endY++;
        }
        vs_create(s->c[0][x], s->c[1][y], s->c[2][lastStartZ], s->c[0][endX + 1], s->c[1][endY + 1], s->c[2][z], &bx);
        if (vs_joinUnoptimized(cur, 0, &bx, 0, OP_OR, nxt)) return VS_OVF;
        VS *tp = cur; cur = nxt; nxt = tp;
        lastStartZ = -1;
      }
    }
  }
#undef W_FULL
#undef W_STRIP
#undef W_CLEAR
  if (cur != o) vs_copy(o, cur);
  return VS_OK;
}
/* Shapes.join(first, second, op) = joinUnoptimized(...).optimize() [Shapes:135-137]; Shapes.or = join(OR) [Shapes:127-129] */
/* @ref Java: [Shapes:135-137] [Shapes:127-129] (no Lean model: linked directly) */
static int vs_join(const VS *f, const double *offF, const VS *s, const double *offS, int op, VS *o) {
  VS t;
  if (vs_joinUnoptimized(f, offF, s, offS, op, &t)) return VS_OVF;
  return vs_optimize(&t, o);
}
/* @ref Java: [Shapes:127-129] (no Lean model: linked directly) */
static int vs_or(const VS *f, const VS *s, VS *o) { return vs_join(f, 0, s, 0, OP_OR, o); }
/* Shapes.joinIsNotEmpty(first, second, op) [Shapes:175-230] (BlockCollisions: moved block shape AND entity box) */
/* @ref Java: [Shapes:175-230] (no Lean model: linked directly) */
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
#include "blockshapes.h"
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
  for (int up = 0; up < 2; up++) for (int x = 0; x < 81; x++) vsh_add(WALL(up, x % 3, x / 3 % 3, x / 9 % 3, x / 27));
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
/* PistonMovingBlockEntity.getCollisionShape [PistonMovingBlockEntity:347-375] from the BE's fields (progress in halves):
   pistonHeadShape = extended piston shape for a retracting source piston, else empty; NOCLIP (noclip = the direction set
   during moveCollidedEntities, -1 = null) returns it alone while progress < 1; otherwise Shapes.or(pistonHeadShape,
   state.getCollisionShape().move(step * extendedProgress)) with state = PISTON_HEAD[facing, short] for the source,
   the moved state otherwise; extendedProgress = extending ? progress - 1 : 1 - progress (float) [:104-106] */
/* @ref Java: [PistonMovingBlockEntity:347-375] (no Lean model: linked directly) */
static int vs_movingShape(BS moved, int dir, int extending, int source, int progressHalves, int noclip, VS *o) {
  const VS *hs = &VS_EMPTY_SHAPE;
  if (!extending && source && TY(moved) == T_PISTON) { hs = vs_stateShape(PISTON(B2(moved), FA(moved), 1)); if (!hs) return VS_OVF; }
  float progress = (float)progressHalves * 0.5f;
  int movement = extending ? dir : (dir ^ 1);   /* getMovementDirection [PistonMovingBlockEntity:210-212] */
  if ((double)progress < 1.0 && noclip == movement) { vs_copy(o, hs); return VS_OK; }
  BS st = source ? HEAD(0, dir, extending != (1.0f - progress < 0.25f)) : moved;
  const VS *ms = vs_stateShape(st);
  if (!ms) return VS_OVF;
  float ep = extending ? progress - 1.0f : 1.0f - progress;
  float fx = (float)VS_STEP[dir][0] * ep, fy = (float)VS_STEP[dir][1] * ep, fz = (float)VS_STEP[dir][2] * ep;
  VS mv;
  vs_move(ms, (double)fx, (double)fy, (double)fz, &mv);
  return vs_or(hs, &mv, o);
}
/* BlockState.getCollisionShape(level, pos) as the engine sees it (CollisionContext.empty()); moving_piston reads its
   block entity via getBE (none -> empty, [MovingPistonBlock:100-103]); the result is either a table shape or *tmp */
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
