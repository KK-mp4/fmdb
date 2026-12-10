/* drv_pinhole.c: PIN-HOLE problem driver (ai/lean/UM/BruteMain.lean: unrank / keep / pin-hole setup) on the engine
   (engine/umengine.h) and the run layer (engine/umrun.h). Same CLI and output bytes as the locked ../umflat.c:
     umpinhole series k newmask lmax tmax y0 s1 J lo hi   -> one outcome byte per raw index on stdout (binary)
     umpinhole series k newmask lmax tmax y0 s1 B seed n  -> time n random unpruned attempts (stderr)          */
#include "engine/umrun.h"
typedef struct { int series, k, newMask, lmax, tmax, y0, s1; } Cfg;

static BS digitBS(int series, int d) {
  if (series == 0) {
    switch (d) { case 0: return OBS(D_DOWN, 0); case 1: return OBS(D_UP, 0); case 2: return NOTE(I_HARP, 0, 0);
                 case 3: return (BS)T_GLASS; case 4: return LAMP(0); default: return (BS)T_SAND; }
  }
  switch (d) { case 0: return OBS(D_DOWN, 0); case 1: return OBS(D_UP, 0); case 2: return PISTON(0, D_UP, 0);
               case 3: return AIR; case 4: return PISTON(0, D_DOWN, 0); case 5: return RSB; default: return NOTE(I_HARP, 0, 0); }
}


static St *ST;
/* returns the outcome byte; *gtOut = n */
static int simulate(Cfg *c, const int *d, int L, int *gtOut) {
  St *s = ST;
  volatile int n = 1;
  int code = setjmp(s->jb);
  if (code) { *gtOut = n; return code; }
  um_reset(s, -BX / 2, c->y0 - BY / 2, -BZ / 2);
  P3 c0 = {0, c->y0, 0};
  Pos col = toIx(s, c0);
  writeCell(s, col, PISTON(0, D_UP, 0));
  writeCell(s, rel(col, D_UP, 1), PISTON(1, D_DOWN, 0));
  for (int i = 0; i < L; i++) { BS b = digitBS(c->series, d[i]); if (!isAirB(b)) writeCell(s, rel(col, D_UP, 2 + i), b); }
  Pos trig = rel(col, D_DOWN, 1);
  (void)cmut(s, trig);                     /* trig is a candidate cell from the start (`init`) */
  setBlock(s, NF, trig, RSB, 3, 512);      /* poke */
  serverTick(s, NF);
  setBlock(s, NF, trig, AIR, 3, 512);      /* poke air */
  int r = um_classify(s, c->tmax, &n, 0, 0);
  *gtOut = n; return r;
}

static int keepT(Cfg *c, const int *d, int L) {
  int hasNew = 0;
  for (int i = 0; i < L; i++) if ((c->newMask >> d[i]) & 1) hasNew = 1;
  if (!hasNew) return 0;
#define ISAIR(x) (c->series == 1 && (x) == 3)
#define ISPU(x) (c->series == 1 && (x) == 2)
#define ISPD(x) (c->series == 1 && (x) == 4)
  if (c->series == 0 && c->s1) {
    int d0 = L > 0 ? d[0] : 99, d1 = L > 1 ? d[1] : 99;
    int cond = d0 == 2 || d0 == 4 || d0 == 5;
    if (!(d0 == 1 || (cond && d1 == 1))) return 0;
  }
  if (ISAIR(d[L - 1])) return 0;
  int i0 = L;
  for (int i = 0; i < L; i++) if (i0 == L && ISAIR(d[i])) i0 = i;
  if (1 + i0 > 12) return 0;
  for (int i = 0; i < L; i++) if (ISAIR(d[i])) {
    int ok = (i >= 1 && ISPU(d[i - 1])) || (i + 1 < L && ISPD(d[i + 1]));
    if (!ok) return 0;
  }
  for (int i = 0; i < L; i++) if (!ISAIR(d[i])) {
    int ok = i + 2 <= 12;
    for (int j = 0; j < L; j++) {
      if (j < i && ISPU(d[j]) && i - j <= 12) ok = 1;
      if (j > i && ISPD(d[j]) && j - i <= 12) ok = 1;
    }
    if (!ok) return 0;
  }
  return 1;
}
static uint64_t ipow(uint64_t k, int e) { uint64_t r = 1; while (e--) r *= k; return r; }
static uint64_t PW[64];
static int unrank(Cfg *c, uint64_t idx, int *d) {
  if (!PW[0]) for (int l = 0; l < 40; l++) PW[l] = ipow(c->k, l);
  uint64_t rem = idx; int L = 1;
  while (rem >= PW[L]) { rem -= PW[L]; L++; }
  for (int i = 0; i < L; i++) { d[i] = (int)(rem % c->k); rem /= c->k; }
  return L;
}
int main(int argc, char **argv) {
  if (argc == 5 && !strcmp(argv[1], "T")) {
    ST = calloc(1, sizeof(St));
    for (long i = 0; i < NCELL; i++) ST->cell[i] = AIRCELL;
    fprintf(stderr, "T mode moved to umcases (drv_cases.c)\n"); return 2;
  }
  if (argc != 11) { fprintf(stderr, "usage: umpinhole series k newmask lmax tmax y0 s1 (J lo hi | B seed n)\n"); return 2; }
  Cfg c = {atoi(argv[1]), atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), atoi(argv[6]), atoi(argv[7])};
  ST = calloc(1, sizeof(St));
  for (int i = 0; i < NCELL; i++) ST->cell[i] = AIRCELL;
  uint64_t a = strtoull(argv[9], 0, 10), b = strtoull(argv[10], 0, 10);
  int d[64]; long nsim = 0, ngt = 0; double t0 = now();
  if (argv[8][0] == 'J') {
    uint8_t *out = malloc(b - a);
    for (uint64_t idx = a; idx < b; idx++) {
      int L = unrank(&c, idx, d), gt;
      if (!keepT(&c, d, L)) { out[idx - a] = 255; continue; }
      out[idx - a] = (uint8_t)simulate(&c, d, L, &gt); nsim++; ngt += gt;
    }
    fwrite(out, 1, b - a, stdout);
  } else {
    uint64_t tot = 0; for (int l = 1; l <= c.lmax; l++) tot += ipow(c.k, l);
    uint64_t x = a + 88172645463325252ull; long acc = 0;
    while (nsim < (long)b) {
      x ^= x << 13; x ^= x >> 7; x ^= x << 17;
      int L = unrank(&c, x % tot, d), gt;
      if (!keepT(&c, d, L)) continue;
      acc += simulate(&c, d, L, &gt); nsim++; ngt += gt;
    }
    if (acc == 42) puts("");
  }
  double t1 = now();
  fprintf(stderr, "umpinhole: %ld sims, %ld gt, %.3f s, %.1f us/sim, %.3f us/gt\n", nsim, ngt, t1 - t0,
          1e6 * (t1 - t0) / (nsim ? nsim : 1), 1e6 * (t1 - t0) / (ngt ? ngt : 1));
  return 0;
}
