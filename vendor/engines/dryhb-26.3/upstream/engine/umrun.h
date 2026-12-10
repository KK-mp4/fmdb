/* umrun.h: problem-independent RUN layer on top of umengine.h (= BruteMain.simulate without the pin-hole setup).
   A driver (drv_*.c) builds the start state and the trigger, then calls um_classify, which steps serverTick and
   returns the outcome byte:
     0..239 dead after that many gt, 240 dead after >= 240, 250 repeats shifted (flying machine), 251 repeats in place,
     252 undecided at tmax, 253 out of the model's scope (longjmp), 254 C box/array overflow (longjmp or pools full),
     or the non-zero value of the driver's win hook (um_win: called after every tick, 0 = go on).
   Repeat detection = BruteMain.simulate: exact snapshot equality (non-air cells relative to the min corner + live BE; Core_entities: + live entities, exact;
   dead also requires no live entity;
   (progress, dir, extending) + pending ticks relative to the min corner and gameTime), order-independent hash prefilter.
   Usage in a driver (setjmp must be in the driver's frame, the engine longjmps into it):
     volatile int n = 1; int code = setjmp(s->jb); if (code) return code;   (gt = n)
     um_reset(s, ox, oy, oz); writeCell(...)...; trigger...; serverTick(s, NF);
     return um_classify(s, tmax, &n, hook, ctx);                              */
#ifndef UMRUN_H
#define UMRUN_H
#include "umengine.h"
static int NF = 64;   /* engine fuel: 64 in umbrute, 100000 in umtest */
#define um_reset resetSt
/* @ref C-only [H]: empties the state for a new run (touched cells back to AIR; no ticks, events, block entities or queued updates; gameTime 0) at a new box origin */
static void resetSt(St *s, int ox, int oy, int oz) {
  for (int i = 0; i < s->ntl; i++) { int c = s->tlist[i]; s->cell[c] = AIRCELL; s->touched[c] = 0; }
  s->ntl = 0; s->ox = ox; s->oy = oy; s->oz = oz;
  s->gameTime = 0; s->subTick = 0; s->nticks = 0; s->nev = 0; s->handling = 0;
  s->nbes = 0; s->nwr = 0; s->ntickers = 0; s->npend = 0; s->tickingBE = 0;
  s->nstack = 0; s->nadded = 0; s->upCount = 0;
  s->nent = 0; s->nlive = 0; s->entIds = 0; s->entSeq = 0; s->noclip = -1;
}
/* Repeat detection = BruteMain.simulate: exact snapshot equality of (non-air cells relative to the min corner, with the
   live BE's (progress, dir, extending); pending ticks in list order relative to the min corner and to gameTime).
   Cells are kept unsorted: an order-independent hash (like BruteMain.fastHash) is the pre-filter, and on a hash hit the
   two cell sets are compared exactly (positions are distinct, so set equality = equality of Lean's sorted lists). */
typedef struct { int32_t x, y, z; BS b; int32_t be; } SCell;   /* be = -1 or progress | dir<<4 | ext<<8 */
typedef struct { int32_t x, y, z, type; int64_t dt; } STk;
/* entity part (Core_entities): every field a later tick can read; position relative to the snapshot base (exact: x - base
   is exactly representable), plus the rank of the entity's section-entry order (relative order inside sections) */
typedef struct { uint8_t type, onGround, hColl, vColl, vCollBelow, noBlocks, hasSup, hurt, cancelDrop; BS bs; int32_t time, rank, fdMax, nmv;
                 float fdPer; int32_t sup[3]; double p[3], v[3], fd;
                 float yRot; uint8_t flipped, enabled, invKind[MC_SLOTS], invCnt[MC_SLOTS]; int32_t fuel, fuse; double push[3]; } SEnt;   /* Core_tnt: + PrimedTnt fuse */   /* + minecart state */
typedef struct { int nc, nt, ne; P3 base; uint64_t h; int off, toff, eoff; } Snap;
#define POOL (1 << 22)
static SCell cpool[POOL]; static STk tpool[POOL / 4]; static SEnt epool[POOL / 16];
static int cuse, tuse, euse;

/* @ref C-only [H]: 64-bit FNV-style mixing step of the snapshot hash pre-filter; a collision only costs an exact comparison (snapEq), never a wrong outcome */
static inline uint64_t mix64(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ull; }
/* @ref C-only [H]: snapshot for repeat detection as in BruteMain.simulate: non-air cells relative to their min corner with the live block entity (progress, dir, extending), plus pending ticks relative to that corner and to gameTime; returns 0 when the pool is full (-> 254) */
static int takeSnap(St *s, Snap *sn) {
  if (cuse + s->ntl > POOL || tuse + s->nticks > POOL / 4 || euse + s->nlive > POOL / 16) return 0;
  SCell *c = cpool + cuse; int nc = 0;
  P3 base = {0, 0, 0};
  for (int i = 0; i < s->ntl; i++) {
    int ci = s->tlist[i];
    if (isAirB(s->cell[ci].bs)) continue;
    P3 q = toP3(s, ci);
    int id = s->cell[ci].be, bev = -1;
    if (id >= 0 && !s->bes[id].removed) bev = s->bes[id].progress | s->bes[id].dir << 4 | s->bes[id].extending << 8;
    SCell e = {q.x, q.y, q.z, s->cell[ci].bs, bev};
    if (!nc) base = q;
    else { if (q.x < base.x) base.x = q.x; if (q.y < base.y) base.y = q.y; if (q.z < base.z) base.z = q.z; }
    c[nc++] = e;
  }
  if (!nc) for (int i = 0, f = 1; i < s->nent; i++) if (!s->ents[i].removed) {   /* no cells: base from the entities */
    const Ent *e = &s->ents[i]; P3 q = {e->bp[0], e->bp[1], e->bp[2]};
    if (f) { base = q; f = 0; } else { if (q.x < base.x) base.x = q.x; if (q.y < base.y) base.y = q.y; if (q.z < base.z) base.z = q.z; }
  }
  uint64_t h = 0;
  for (int i = 0; i < nc; i++) {
    c[i].x -= base.x; c[i].y -= base.y; c[i].z -= base.z;
    uint64_t v = mix64(14695981039346656037ull, (uint64_t)(c[i].x + 64 * c[i].y + 4096 * c[i].z));
    v = mix64(v, c[i].b); v = mix64(v, (uint64_t)(int64_t)c[i].be);
    h += v;
  }
  STk *t = tpool + tuse;
  for (int i = 0; i < s->nticks; i++) {
    P3 q = toP3(s, s->ticks[i].pos);
    STk e = {q.x - base.x, q.y - base.y, q.z - base.z, s->ticks[i].type, s->ticks[i].trigger - s->gameTime};
    t[i] = e;
    h = mix64(h, (uint64_t)(e.x + 64 * e.y + 4096 * e.z + 262144 * e.type));
    h = mix64(h, (uint64_t)e.dt);
  }
  SEnt *en = epool + euse; int ne = 0;
  for (int i = 0; i < s->nent; i++) {   /* EntityTickList order */
    const Ent *e = &s->ents[i]; if (e->removed) continue;
    SEnt x; memset(&x, 0, sizeof x);
    x.type = e->type; x.onGround = e->onGround; x.hColl = e->hColl; x.vColl = e->vColl; x.vCollBelow = e->vCollBelow;
    x.noBlocks = e->noBlocks; x.hasSup = e->hasSup; x.hurt = e->hurt; x.cancelDrop = e->cancelDrop; x.bs = e->bs;
    x.time = e->time; x.fdMax = e->fdMax; x.fdPer = e->fdPer; x.nmv = e->nmv;
    if (e->hasSup) { x.sup[0] = e->sup[0] - base.x; x.sup[1] = e->sup[1] - base.y; x.sup[2] = e->sup[2] - base.z; }
    x.p[0] = e->p[0] - base.x; x.p[1] = e->p[1] - base.y; x.p[2] = e->p[2] - base.z;
    x.v[0] = e->v[0]; x.v[1] = e->v[1]; x.v[2] = e->v[2]; x.fd = e->fallDistance;
    if (e->type == ET_TNT) x.fuse = e->fuse;
    if (isCart(e)) {   /* minecart: yRot, flipped, hopper enabled, furnace fuel / push, slots (onRails / consumed: never read across ticks) */
      x.yRot = e->yRot; x.flipped = e->flipped; x.enabled = e->enabled; x.fuel = e->fuel;
      x.push[0] = e->push[0]; x.push[1] = e->push[1]; x.push[2] = e->push[2];
      memcpy(x.invKind, e->invKind, sizeof x.invKind); memcpy(x.invCnt, e->invCnt, sizeof x.invCnt);
    }
    for (int j = 0; j < s->nent; j++) if (!s->ents[j].removed && s->ents[j].seq < e->seq) x.rank++;
    en[ne++] = x;
    uint64_t hv; memcpy(&hv, &x.p[0], 8); h = mix64(h, hv); memcpy(&hv, &x.p[1], 8); h = mix64(h, hv); memcpy(&hv, &x.p[2], 8); h = mix64(h, hv);
    h = mix64(h, (uint64_t)x.time);
  }
  sn->nc = nc; sn->nt = s->nticks; sn->ne = ne; sn->base = base; sn->h = h; sn->off = cuse; sn->toff = tuse; sn->eoff = euse;
  return 1;
}
/* @ref C-only [H]: exact equality of two snapshots (same tick list in order, same cell set): same machine state up to translation */
static int snapEq(Snap *a, Snap *o) {
  if (a->nc != o->nc || a->nt != o->nt || a->ne != o->ne || a->nc + a->ne == 0) return 0;
  if (a->ne && memcmp(epool + a->eoff, epool + o->eoff, sizeof(SEnt) * a->ne)) return 0;   /* bitwise: exact doubles (memset-padded) */
  for (int j = 0; j < a->nt; j++) { STk *x = &tpool[o->toff + j], *y = &tpool[a->toff + j];
    if (x->x != y->x || x->y != y->y || x->z != y->z || x->type != y->type || x->dt != y->dt) return 0; }
  SCell *ca = cpool + a->off, *co = cpool + o->off;
  for (int i = 0; i < a->nc; i++) {
    int f = 0;
    for (int j = 0; j < o->nc && !f; j++)
      f = co[j].x == ca[i].x && co[j].y == ca[i].y && co[j].z == ca[i].z && co[j].b == ca[i].b && co[j].be == ca[i].be;
    if (!f) return 0;
  }
  return 1;
}

typedef int (*um_win)(St *s, int gt, void *ctx);   /* custom win/stop check, called after every tick; 0 = go on */

/* the loop of BruteMain.simulate after the trigger tick; *n = gt counter (1 after the trigger tick), updated in place */
/* @ref C-only [H]: outcome loop of BruteMain.simulate: dead when nothing is pending, 250 repeat shifted (flying machine), 251 repeat in place, 252 undecided at tmax, or the driver's win code; same bytes as umbrute on every checked run */
static int um_classify(St *s, int tmax, volatile int *n, um_win win, void *ctx) {
  static Snap hist[1024]; int nh = 0;
  cuse = tuse = euse = 0;
  for (int it = 0; it < tmax; it++) {
    if (s->nticks == 0 && s->nev == 0 && s->ntickers == 0 && s->npend == 0 && s->nlive == 0) return *n <= 239 ? *n : 240;
    if (s->nev == 0) {
      Snap a;
      if (!takeSnap(s, &a)) return 254;
      for (int i = 0; i < nh; i++) {
        if (hist[i].h != a.h || !snapEq(&a, &hist[i])) continue;
        return hist[i].base.x == a.base.x && hist[i].base.y == a.base.y && hist[i].base.z == a.base.z ? 251 : 250;
      }
      if (nh >= 1024) return 254;
      cuse += a.nc; tuse += a.nt; euse += a.ne; hist[nh++] = a;
    }
    serverTick(s, NF);
    *n = *n + 1;
    if (win) { int w = win(s, *n, ctx); if (w) return w; }
  }
  return 252;
}
/* @ref C-only [H]: wall-clock seconds for timing reports; no effect on the simulation */
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
#endif
