/* drv_cases.c: test-case driver of MCB1.7.3/Core_rails (Minecraft Beta 1.7.3). Same input and the same canonical text trace as
   oracle/WSim.java, so the two can be compared line by line (tests/wsim_check.py).
   umcases start.txt trigger.txt maxTicks
   start.txt: `x y z <block> [meta=N]` (first line wins, placed silently, no updates) and `entity <minecart|chest_minecart|furnace_minecart>
   x y z mx my mz [fuel=N pushx=D pushz=D seed=N]`. trigger.txt: poke x y z <block> [meta=N] (setBlockAndMetadataWithNotify) | pulse x y z
   [meta=N] (a lever with bit 8 set, default meta 5, removed with setBlockWithNotify(0) after the first tick) | use x y z (blockActivated:
   lever, trapdoor) | update x y z (onNeighborBlockChange with neighbour id 0) | noauto.
   Trace per tick: `T t`, `B x y z name meta [| piston ...]` for the box (bounds +- 16) sorted (y, z, x), `L` tile entities in
   loadedTileEntityList order, `K` pending ticks, `E` entities (doubles as raw hex bits). */
#include "engine/bengine.h"
static int R = 16;
static long LO[3], HI[3];
static int split(char *l, char **tok) { int n = 0; for (char *t = strtok(l, " \t\r\n"); t && n < 64; t = strtok(0, " \t\r\n")) tok[n++] = t; return n; }
static int kvInt(char **tok, int from, int n, const char *k, int def) {
  size_t L = strlen(k);
  for (int i = from; i < n; i++) if (!strncmp(tok[i], k, L) && tok[i][L] == '=') return atoi(tok[i] + L + 1);
  return def;
}
static void teStr(St *s, const TE *t, char *o) {
  uint32_t pr, lp; memcpy(&pr, &t->progress, 4); memcpy(&lp, &t->last, 4);
  (void)s;
  sprintf(o, "piston %s meta=%d dir=%d ext=%d head=%d prog=%x last=%x%s%s", BNAME(t->sid), t->smeta, t->facing, t->ext, t->head, pr, lp,
          t->hasWorld ? "" : " noworld", t->invalid ? " inv" : "");
}
static int cmpNTE(const void *a, const void *b) { return nteLess(a, b) ? -1 : nteLess(b, a) ? 1 : 0; }
static void dump(St *s, int t) {
  char tb[256];
  printf("T %d\n", t);
  for (long y = LO[1]; y <= HI[1]; y++) for (long z = LO[2]; z <= HI[2]; z++) for (long x = LO[0]; x <= HI[0]; x++) {
    int id = getId(s, (int)x, (int)y, (int)z), m = getMeta(s, (int)x, (int)y, (int)z), te = teAt(s, (int)x, (int)y, (int)z);
    if (id == 0 && te < 0 && m == 0) continue;
    printf("B %ld %ld %ld %s %d", x, y, z, BNAME(id), m);
    if (te >= 0) { teStr(s, &s->tes[te], tb); printf(" | %s", tb); }
    printf("\n");
  }
  for (int i = 0; i < s->nloaded; i++) { const TE *e = &s->tes[s->loaded[i]]; teStr(s, e, tb); printf("L %d %d %d %s\n", e->x, e->y, e->z, tb); }
  static NTE k[MAXTK]; memcpy(k, s->tk, sizeof(NTE) * (size_t)s->ntk); qsort(k, (size_t)s->ntk, sizeof(NTE), cmpNTE);
  for (int i = 0; i < s->ntk; i++) printf("K %d %d %d %s %lld\n", k[i].x, k[i].y, k[i].z, BNAME(k[i].id), (long long)k[i].time);
  entDump(s);
}
typedef struct { int x, y, z, id, meta; } PB;
static St S;
int main(int argc, char **argv) {
  if (argc != 4) { fprintf(stderr, "usage: umcases start.txt trigger.txt maxTicks\n"); return 2; }
  int m = atoi(argv[3]);
  static PB init[1 << 14]; int ni = 0;
  static char trigL[512][8192]; int nt = 0;
  static char l[8192]; char *tok[64];
  long mn[3] = {1L << 30, 1L << 30, 1L << 30}, mx[3] = {-(1L << 30), -(1L << 30), -(1L << 30)};
  FILE *fp = fopen(argv[1], "r"); if (!fp) { perror(argv[1]); return 2; }
  while (fgets(l, sizeof l, fp)) {
    int n = split(l, tok); if (!n || tok[0][0] == '#') continue;
    if (!strcmp(tok[0], "entity")) { entParse(tok, n); continue; }
    if (n < 4) return 2;
    PB *o = &init[ni++]; o->x = atoi(tok[0]); o->y = atoi(tok[1]); o->z = atoi(tok[2]);
    o->id = blockIdOf(tok[3]); if (o->id < 0 || o->id == B_MOVING) { fprintf(stderr, "UNSUPPORTED block %s\n", tok[3]); return 3; }
    o->meta = kvInt(tok, 4, n, "meta", 0);
    long c[3] = {o->x, o->y, o->z}; for (int a = 0; a < 3; a++) { if (c[a] < mn[a]) mn[a] = c[a]; if (c[a] > mx[a]) mx[a] = c[a]; }
  }
  fclose(fp);
  fp = fopen(argv[2], "r"); if (!fp) { perror(argv[2]); return 2; }
  while (fgets(l, sizeof l, fp)) {
    static char c2[8192]; snprintf(c2, sizeof c2, "%s", l);
    int n = split(c2, tok); if (!n || tok[0][0] == '#') continue;
    snprintf(trigL[nt++], 8192, "%s", l);
    if (n >= 4) { long c[3] = {atol(tok[1]), atol(tok[2]), atol(tok[3])}; for (int a = 0; a < 3; a++) { if (c[a] < mn[a]) mn[a] = c[a]; if (c[a] > mx[a]) mx[a] = c[a]; } }
  }
  fclose(fp);
  for (int a = 0; a < 3; a++) { LO[a] = mn[a] - R; HI[a] = mx[a] + R; }
  if (LO[1] < 0) LO[1] = 0;
  if (HI[1] > 127) HI[1] = 127;
  St *s = &S;
  volatile int t = 0;
  int code = setjmp(s->jb);
  if (code) { printf("ABORT %d at tick %d %s\n", code, t, code == 253 ? OOSWHY : "box/capacity"); return 0; }
  resetSt(s, (int32_t)((mn[0] + mx[0]) / 2 - BX / 2), (int32_t)((mn[1] + mx[1]) / 2 - BY / 2), (int32_t)((mn[2] + mx[2]) / 2 - BZ / 2));
  for (int i = 0; i < ni; i++) {
    if (init[i].y < 0 || init[i].y >= WH) continue;
    long q = cidx(s, init[i].x, init[i].y, init[i].z); if (q < 0) OVF(s);
    if (s->touched[q]) continue;                                             /* first line wins */
    Cell *c = cmut(s, init[i].x, init[i].y, init[i].z); c->id = (uint8_t)init[i].id; c->meta = (uint8_t)init[i].meta;
  }
  entInit(s);
  int pulse[256][3], np = 0;
  for (int i = 0; i < nt; i++) {
    int n = split(trigL[i], tok);
    int x = 0, y = 0, z = 0; if (n >= 4) { x = atoi(tok[1]); y = atoi(tok[2]); z = atoi(tok[3]); }
    if (!strcmp(tok[0], "poke")) { int id = blockIdOf(tok[4]); if (id < 0) { fprintf(stderr, "UNSUPPORTED block\n"); return 3; } setBlockAndMetadataWithNotify(s, x, y, z, id, kvInt(tok, 5, n, "meta", 0)); }
    else if (!strcmp(tok[0], "pulse")) { setBlockAndMetadataWithNotify(s, x, y, z, B_LEVER, 8 | kvInt(tok, 4, n, "meta", 5)); pulse[np][0] = x; pulse[np][1] = y; pulse[np++][2] = z; }
    else if (!strcmp(tok[0], "use")) blockActivate(s, x, y, z);
    else if (!strcmp(tok[0], "update")) { int id = getId(s, x, y, z); if (id > 0) blockOnNeighborChange(s, id, x, y, z, 0); }
    else if (!strcmp(tok[0], "noauto")) {}
    else { fprintf(stderr, "bad trigger %s\n", tok[0]); return 2; }
  }
  dump(s, 0);
  for (t = 1; t <= m; t++) {
    s->depth = 0;
    clientTick(s);
    if (t == 1) for (int i = 0; i < np; i++) setBlockWithNotify(s, pulse[i][0], pulse[i][1], pulse[i][2], 0);
    dump(s, t);
  }
  return 0;
}
