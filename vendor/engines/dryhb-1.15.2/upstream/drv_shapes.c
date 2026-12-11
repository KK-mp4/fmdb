/* drv_shapes.c: SHAPES problem driver (geometry kind "shapes", ai/testing/bruteforce/shapes.py) on engine/umengine.h +
   engine/umrun.h. A state = placement (cells) x labelling (blocks) x piston facings x trigger piston, decoded exactly like
   shapes.Table.decode from the table file shapes.py wrote (so C and Python cannot disagree on what an index means).
   Start: the placement centred in the world box, placed silently (writeCell), pistons retracted; one block update to the
   trigger piston (= umtest `update x y z`), then serverTick + the run layer's outcome loop (fuel 64 = umbrute's).
   World restriction: the world box [wo, wo + ws) per axis, ws <= 16 (C box 30^3, margin 6 + 1). A non-air cell outside it ->
   249 (out of world). 254 = C capacity overflow.
     umshapes TABLE tmax wox woy woz wsx wsy wsz J lo hi  -> one outcome byte per raw index on stdout (binary)
     umshapes TABLE tmax wox woy woz wsx wsy wsz B seed n -> time n random attempts (stderr)
     umshapes TABLE tmax wox woy woz wsx wsy wsz S idx     -> the start state + trigger of idx as umtest lines (check) */
#include "engine/umrun.h"
#define OUT_OF_WORLD 249
#define WMAX (BX - 2 * MG - 2)   /* world + 1 cell each side inside the box inner region: leaving the world is seen first */

typedef struct { int n, cnt; int8_t *cells; } Size;
typedef struct { int n, np, nlab; uint8_t *labs; const Size *pl; uint64_t nf, nt, size, off; } Sec;
static struct { int ncodes; BS kind[32]; int piston[32], sticky[32]; int nfac; uint8_t fac[6]; int mixed; int nsz, nsec; Size sz[64]; Sec *sec; uint64_t total; } T;
static int TMAX; static P3 WO, WS; static St *ST;

static uint32_t rd32(FILE *fp) { uint32_t v; if (fread(&v, 4, 1, fp) != 1) { fprintf(stderr, "short table\n"); exit(2); } return v; }
static void rdn(FILE *fp, void *p, size_t n) { if (fread(p, 1, n, fp) != n) { fprintf(stderr, "short table\n"); exit(2); } }
/* = shapes.Table._write (format UMSH3) */
static void readTable(const char *f) {
  FILE *fp = fopen(f, "rb"); if (!fp) { perror(f); exit(2); }
  char mg[5]; rdn(fp, mg, 5); if (memcmp(mg, "UMSH3", 5)) { fprintf(stderr, "bad table %s\n", f); exit(2); }
  T.ncodes = rd32(fp); if (T.ncodes > 32) exit(2);
  for (int i = 0; i < T.ncodes; i++) {
    char nm[256]; int L = fgetc(fp); if (L < 0) exit(2); rdn(fp, nm, L); nm[L] = 0; T.piston[i] = T.sticky[i] = 0;
    if (!strcmp(nm, "slime_block")) T.kind[i] = T_SLIME;
    else if (!strcmp(nm, "honey_block")) T.kind[i] = T_HONEY;
    else if (!strcmp(nm, "redstone_block")) T.kind[i] = RSB;
    else if (!strcmp(nm, "sandstone")) T.kind[i] = T_SAND;
    else if (!strcmp(nm, "glass")) T.kind[i] = T_GLASS;
    else if (!strcmp(nm, "piston")) T.piston[i] = 1;
    else if (!strcmp(nm, "sticky_piston")) { T.piston[i] = 1; T.sticky[i] = 1; }
    else { fprintf(stderr, "block %s not supported by drv_shapes.c (facing-free blocks and pistons only)\n", nm); exit(2); }
  }
  T.nfac = rd32(fp); if (T.nfac < 1 || T.nfac > 6) exit(2); rdn(fp, T.fac, T.nfac);
  for (int i = 0; i < T.nfac; i++) if (T.fac[i] > 5) exit(2);
  T.mixed = rd32(fp) & 1;
  T.nsz = rd32(fp); if (T.nsz > 64) exit(2);
  for (int i = 0; i < T.nsz; i++) { T.sz[i].n = rd32(fp); T.sz[i].cnt = rd32(fp); size_t m = (size_t)T.sz[i].n * T.sz[i].cnt * 3; T.sz[i].cells = malloc(m + 1); rdn(fp, T.sz[i].cells, m); }
  T.nsec = rd32(fp); T.sec = calloc(T.nsec + 1, sizeof(Sec)); uint64_t off = 0;
  for (int k = 0; k < T.nsec; k++) {
    Sec *s = &T.sec[k]; s->n = rd32(fp); s->np = rd32(fp); s->nlab = rd32(fp);
    size_t m = (size_t)s->nlab * s->n; s->labs = malloc(m + 1); rdn(fp, s->labs, m);
    s->pl = 0; for (int i = 0; i < T.nsz; i++) if (T.sz[i].n == s->n) s->pl = &T.sz[i];
    if (!s->pl || s->n > 16) { fprintf(stderr, "bad section\n"); exit(2); }
    s->nf = 1; for (int i = 0; i < s->np; i++) s->nf *= T.nfac; s->nt = s->np ? s->np : 1;
    s->size = (uint64_t)s->pl->cnt * s->nlab * s->nf * s->nt; s->off = off; off += s->size;
  }
  T.total = off; fclose(fp);
}
static uint64_t total(void) { return T.total; }

typedef struct { int n; P3 p[16]; BS b[16]; int trig, pruned; } State;
/* = shapes.Table.decode + Table.state (centring in the world box) */
static void decode(uint64_t idx, State *o) {
  int k = 0; while (k + 1 < T.nsec && T.sec[k + 1].off <= idx) k++;
  const Sec *sc = &T.sec[k]; idx -= sc->off;
  int t = (int)(idx % sc->nt); idx /= sc->nt; uint64_t f = idx % sc->nf; idx /= sc->nf; int lb = (int)(idx % sc->nlab); int pl = (int)(idx / sc->nlab);
  int n = sc->n; const int8_t *c = sc->pl->cells + (size_t)pl * n * 3; const uint8_t *l = sc->labs + (size_t)lb * n;
  int ext[3] = {0, 0, 0};
  for (int i = 0; i < n; i++) for (int a = 0; a < 3; a++) if (c[i * 3 + a] + 1 > ext[a]) ext[a] = c[i * 3 + a] + 1;
  int off[3] = {WO.x + (WS.x - ext[0]) / 2, WO.y + (WS.y - ext[1]) / 2, WO.z + (WS.z - ext[2]) / 2};
  int j = 0, f0 = -1, same = 1; o->trig = -1; o->n = n;
  for (int i = 0; i < n; i++) {
    P3 p = {c[i * 3] + off[0], c[i * 3 + 1] + off[1], c[i * 3 + 2] + off[2]}; o->p[i] = p;
    int nm = l[i];
    if (T.piston[nm]) {
      int fd = T.fac[f % T.nfac]; f /= T.nfac; o->b[i] = PISTON(T.sticky[nm], fd, 0);
      if (f0 >= 0 && fd != f0) same = 0;
      f0 = fd; if (j == t) o->trig = i; j++;
    }
    else o->b[i] = T.kind[nm];
  }
  o->pruned = T.mixed && same;   /* prune mixed_facing [H]: all pistons face the same way (0 or 1 piston included) */
}

static int outOfWorld(St *s, int gt, void *ctx) {
  (void)gt; (void)ctx;
  for (int i = 0; i < s->ntl; i++) {
    int ci = s->tlist[i]; if (isAirB(s->cell[ci].bs)) continue;
    P3 q = toP3(s, ci);
    if (q.x < WO.x || q.x >= WO.x + WS.x || q.y < WO.y || q.y >= WO.y + WS.y || q.z < WO.z || q.z >= WO.z + WS.z) return OUT_OF_WORLD;
  }
  for (int i = 0; i < s->nent; i++) {   /* Core_entities: an entity whose blockPosition left the world box */
    const Ent *e = &s->ents[i]; if (e->removed) continue;
    if (e->bp[0] < WO.x || e->bp[0] >= WO.x + WS.x || e->bp[1] < WO.y || e->bp[1] >= WO.y + WS.y || e->bp[2] < WO.z || e->bp[2] >= WO.z + WS.z) return OUT_OF_WORLD;
  }
  return 0;
}

static int simulate(uint64_t idx, int *gtOut) {
  St *s = ST; State st; decode(idx, &st);
  if (st.pruned) { *gtOut = 0; return 255; }
  volatile int n = 1;
  int code = setjmp(s->jb);
  if (code) { *gtOut = n; return code; }
  um_reset(s, WO.x - MG - 1, WO.y - MG - 1, WO.z - MG - 1);     /* box inner region starts 1 cell before the world corner */
  for (int i = 0; i < st.n; i++) writeCell(s, toIx(s, st.p[i]), st.b[i]);   /* silent placement */
  if (st.trig >= 0) { Pos tp_ = toIx(s, st.p[st.trig]); neighborChanged(s, NF, get(s, tp_), tp_, T_AIR, 0); }   /* update (umtest `update`) */
  serverTick(s, NF);
  int r = outOfWorld(s, n, 0) ? OUT_OF_WORLD : um_classify(s, TMAX, &n, outOfWorld, 0);
  *gtOut = n; return r;
}

int main(int argc, char **argv) {
  if (argc < 11) { fprintf(stderr, "usage: umshapes TABLE tmax wox woy woz wsx wsy wsz (J lo hi | B seed n | S idx)\n"); return 2; }
  readTable(argv[1]); TMAX = atoi(argv[2]);
  P3 wo = {atoi(argv[3]), atoi(argv[4]), atoi(argv[5])}, ws = {atoi(argv[6]), atoi(argv[7]), atoi(argv[8])}; WO = wo; WS = ws;
  if (WS.x > WMAX || WS.y > WMAX || WS.z > WMAX || WS.x < 1 || WS.y < 1 || WS.z < 1) { fprintf(stderr, "world size must be 1..%d per axis (C box %d, margin %d)\n", WMAX, BX, MG); return 2; }
  ST = calloc(1, sizeof(St));
  for (long i = 0; i < NCELL; i++) ST->cell[i] = AIRCELL;
  uint64_t tot = total(); long nsim = 0, ngt = 0; double t0 = now();
  if (argv[9][0] == 'S') {
    State st; decode(strtoull(argv[10], 0, 10), &st); char b[96];
    for (int i = 0; i < st.n; i++) { bsStr(st.b[i], b); printf("%d %d %d %s\n", st.p[i].x, st.p[i].y, st.p[i].z, b); }
    if (st.trig >= 0) printf("update %d %d %d\n", st.p[st.trig].x, st.p[st.trig].y, st.p[st.trig].z);
    return 0;
  }
  if (argc != 12) { fprintf(stderr, "J lo hi | B seed n\n"); return 2; }
  uint64_t a = strtoull(argv[10], 0, 10), b = strtoull(argv[11], 0, 10);
  if (argv[9][0] == 'J') {
    if (b > tot || a > b) { fprintf(stderr, "range outside 0..%llu\n", (unsigned long long)tot); return 2; }
    uint8_t *out = malloc(b - a + 1);
    for (uint64_t idx = a; idx < b; idx++) { int gt; out[idx - a] = (uint8_t)simulate(idx, &gt); nsim++; ngt += gt; }
    fwrite(out, 1, b - a, stdout);
  } else {
    uint64_t x = a + 88172645463325252ull; long acc = 0;
    for (long tries = 0; nsim < (long)b && tries < 100 * (long)b + 1000; tries++) {   /* pruned states are not attempts */
      x ^= x << 13; x ^= x >> 7; x ^= x << 17; int gt, r = simulate(x % tot, &gt); if (r == 255) continue; acc += r; nsim++; ngt += gt; }
    if (acc == 42) puts("");
  }
  double t1 = now();
  fprintf(stderr, "umshapes: %ld sims, %ld gt, %.3f s, %.2f us/sim\n", nsim, ngt, t1 - t0, 1e6 * (t1 - t0) / (nsim ? nsim : 1));
  return 0;
}
