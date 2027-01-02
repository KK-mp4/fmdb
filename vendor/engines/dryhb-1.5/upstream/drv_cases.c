/* drv_cases.c: test-case driver of MC1.5/Core_tnt (MC 1.5). Same input and the same canonical text trace as oracle/WSim.java, so the
   two can be compared line by line (tests/wsim_check.py).
   umcases start.txt trigger.txt maxTicks
   start.txt: `x y z <block name> [prop=value ...]` (names and properties as in MC1.8/Core_tnt; the driver maps them to 1.5
   id:metadata; note block: note=N powered=0|1 = TileEntityNote fields), first line wins, placed silently (no updates).
   trigger.txt: poke x y z <block> [props] (setBlockAndMetadataWithNotify flags 3) | use x y z (right click on a lever) | pulse x y z (redstone block,
   removed after the first tick) | update x y z (notifyBlockOfNeighborChange from air) | noauto.
   Trace per tick: `T t`, `B x y z id:meta [| TE]` for the box (bounds +- 16) sorted (y, z, x), `L` loaded tile entities in list
   order, `K` pending ticks, `E` entities. */
#include "engine/umengine.h"
static St *ST;
static int R = 16;
static long LO[3], HI[3];
typedef struct { P3 p; BS b; int note, pw; } PB;

static int dirOf(const char *v) { for (int d = 0; d < 6; d++) if (!strcmp(v, DSTR[d])) return d; return -1; }
static int parseState(char **tok, int nt, PB *o) {
  char name[64]; snprintf(name, sizeof name, "%s", tok[0]);
  char kv[16][2][32]; int nkv = 0;
  for (int k = 1; k < nt && nkv < 16; k++) { char *e = strchr(tok[k], '='); if (!e) return 0; *e = 0;
    snprintf(kv[nkv][0], 32, "%s", tok[k]); snprintf(kv[nkv][1], 32, "%s", e + 1); *e = '='; nkv++; }
#define G(key, def) ({ const char *r_ = def; for (int i_ = 0; i_ < nkv; i_++) if (!strcmp(kv[i_][0], key)) r_ = kv[i_][1]; r_; })
#define BB(key) (!strcmp(G(key, "false"), "true") || !strcmp(G(key, "0"), "1"))
#define DD(def) ({ int d_ = dirOf(G("facing", def)); if (d_ < 0) { fprintf(stderr, "bad facing\n"); exit(2); } d_; })
  static const char *TNAME[NTYPES] = {"air", "sandstone", "glass", "redstone_block", "noteblock", "redstone_lamp", "lit_redstone_lamp",
    "piston", "sticky_piston", "piston_head", "piston_extension", "obsidian", "sand", "anvil", "wooden_slab", "double_wooden_slab",
    "fence_gate", "cobblestone_wall", "rail", "golden_rail", "activator_rail", "detector_rail", "tnt", "leaves", "lever"};
  int t = -1; for (int i = 0; i < NTYPES; i++) if (!strcmp(name, TNAME[i])) t = i;
  if (t < 0) { fprintf(stderr, "UNSUPPORTED block %s\n", name); exit(3); }
  int sticky = !strcmp(G("type", "normal"), "sticky"), top = !strcmp(G("half", "bottom"), "top");
  o->note = o->pw = 0;
  switch (t) {
    case T_PISTON: case T_STICKY: o->b = PISTONB(t == T_STICKY, DD("north"), BB("extended")); break;
    case T_HEAD: o->b = HEADB(sticky, DD("north")); break;
    case T_MOVING: o->b = MOVINGB(DD("north") | sticky << 3); break;
    case T_LEVER: {
      int k = -1; for (int j = 0; j < 8; j++) if (!strcmp(G("facing", "north"), LVSTR[j])) k = j;
      if (k < 0) { fprintf(stderr, "bad lever facing\n"); exit(2); }
      o->b = LEVERB(k, !strcmp(G("powered", "false"), "true")); break; }
    case T_NOTE: o->b = (BS)T_NOTE; o->note = atoi(G("note", "0")); o->pw = !strcmp(G("powered", "0"), "1"); break;
    case T_ANVIL: o->b = mk(T_ANVIL, DD("north"), 0, 0, 0); break;
    case T_SLAB: o->b = mk(T_SLAB, 0, 0, top, 0); break;
    case T_GATE: o->b = mk(T_GATE, DD("north"), 0, !strcmp(G("open", "false"), "true"), 0); break;
    case T_LEAVES: o->b = mk(T_LEAVES, 0, strcmp(G("check_decay", "true"), "false") != 0, strcmp(G("decayable", "true"), "false") != 0, 0); break;
    case T_RAIL: case T_PRAIL: case T_ARAIL: case T_DRAIL: {
      int sh = -1; for (int j = 0; j < (t == T_RAIL ? 10 : 6); j++) if (!strcmp(G("shape", "north_south"), RSSTR[j])) sh = j;
      if (sh < 0) { fprintf(stderr, "bad shape\n"); exit(2); }
      o->b = RAILB(t, sh, !strcmp(G("powered", "false"), "true")); break; }
    default: o->b = (BS)t; break;
  }
  return 1;
}
static int split(char *l, char **tok) { int n = 0; for (char *t = strtok(l, " \t\r\n"); t && n < 64; t = strtok(0, " \t\r\n")) tok[n++] = t; return n; }

static int parseBlockName(const char *name, BS *o) { char nm[64]; snprintf(nm, sizeof nm, "%s", name); char *t[1] = {nm}; PB b; parseState(t, 1, &b); *o = b.b; return 1; }
static void teStr(const TE *t, char *o) {
  char b[96];
  if (t->kind == TE_NOTE) { sprintf(o, "note %d %d%s", t->note, t->prevPowered, t->invalid ? " inv" : ""); return; }
  uint32_t pr, lp; memcpy(&pr, &t->progress, 4); memcpy(&lp, &t->lastProgress, 4);
  bsStr(t->state, b);
  sprintf(o, "piston %s dir=%d ext=%d src=%d prog=%x last=%x%s%s", b, t->facing, t->extending, t->source, pr, lp,
          t->hasWorld ? "" : " noworld", t->invalid ? " inv" : "");
}
static int cmpNTE(const void *a, const void *b) { return nteLess(a, b) ? -1 : nteLess(b, a) ? 1 : 0; }
static void dump(St *s, int t) {
  char b[160], tb[256];
  printf("T %d\n", t);
  for (long y = LO[1] > 0 ? LO[1] : 0; y <= (HI[1] < 255 ? HI[1] : 255); y++) for (long z = LO[2]; z <= HI[2]; z++) for (long x = LO[0]; x <= HI[0]; x++) {
    P3 q = {(int)x, (int)y, (int)z}; Pos p = toIx(s, q);
    BS v = get(s, p); int te = s->cell[p].te;
    if (v == AIR && te < 0) continue;
    bsStr(v, b);
    if (te >= 0) { teStr(&s->tes[te], tb); printf("B %ld %ld %ld %s | %s\n", x, y, z, b, tb); }
    else printf("B %ld %ld %ld %s\n", x, y, z, b);
  }
  for (int i = 0; i < s->nloaded; i++) { const TE *e = &s->tes[s->loaded[i]]; P3 q = toP3(s, e->pos); teStr(e, tb); printf("L %d %d %d %s\n", q.x, q.y, q.z, tb); }
  NTE k[MAXTK]; memcpy(k, s->pend, sizeof(NTE) * (size_t)s->npend); qsort(k, (size_t)s->npend, sizeof(NTE), cmpNTE);
  for (int i = 0; i < s->npend; i++) { P3 q = toP3(s, k[i].pos); printf("K %d %d %d %d %lld %d\n", q.x, q.y, q.z, BID[k[i].blk], (long long)k[i].time, k[i].prio); }
  entDump(s);
}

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
    PB *o = &init[ni++]; o->p.x = atoi(tok[0]); o->p.y = atoi(tok[1]); o->p.z = atoi(tok[2]);
    parseState(tok + 3, n - 3, o);
    long c[3] = {o->p.x, o->p.y, o->p.z}; for (int a = 0; a < 3; a++) { if (c[a] < mn[a]) mn[a] = c[a]; if (c[a] > mx[a]) mx[a] = c[a]; }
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
  ST = calloc(1, sizeof(St)); St *s = ST;
  volatile int t = 0;
  int code = setjmp(s->jb);
  if (code) { printf("ABORT %d at tick %d %s\n", code, t, code == 253 ? OOSWHY : "box/capacity"); return 0; }
  resetSt(s, (int32_t)((mn[0] + mx[0]) / 2 - BX / 2), (int32_t)((mn[1] + mx[1]) / 2 - BY / 2), (int32_t)((mn[2] + mx[2]) / 2 - BZ / 2));
  for (int i = 0; i < ni; i++) {
    Pos q = toIx(s, init[i].p);
    if (get(s, q) != AIR) continue;
    if (!validPos(s, q)) continue;
    writeCell(s, q, init[i].b);
    if (TY(init[i].b) == T_NOTE) { int te = newTE(s, TE_NOTE, q); s->tes[te].note = (uint8_t)init[i].note; s->tes[te].prevPowered = (uint8_t)init[i].pw; setTileEntity(s, q, te); }
  }
  entInit(s);
  P3 pulse[256]; int np = 0;
  for (int i = 0; i < nt; i++) {
    int n = split(trigL[i], tok);
    P3 p = {0, 0, 0}; if (n >= 4) { p.x = atoi(tok[1]); p.y = atoi(tok[2]); p.z = atoi(tok[3]); }
    if (!strcmp(tok[0], "poke")) { PB o; parseState(tok + 4, n - 4, &o); setBlockState(s, toIx(s, p), o.b, 3); }
    else if (!strcmp(tok[0], "use")) leverUse(s, toIx(s, p));
    else if (!strcmp(tok[0], "pulse")) { setBlockState(s, toIx(s, p), (BS)T_RSB, 3); pulse[np++] = p; }
    else if (!strcmp(tok[0], "update")) neighborChanged(s, toIx(s, p), T_AIR, toIx(s, p));
    else if (!strcmp(tok[0], "noauto")) {}
    else { fprintf(stderr, "bad trigger %s\n", tok[0]); return 2; }
  }
  dump(s, 0);
  for (t = 1; t <= m; t++) {
    serverTick(s);
    if (t == 1) for (int i = 0; i < np; i++) setBlockState(s, toIx(s, pulse[i]), AIR, 3);
    dump(s, t);
  }
  return 0;
}
