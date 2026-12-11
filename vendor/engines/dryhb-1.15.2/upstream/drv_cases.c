/* drv_cases.c: TEST-CASE driver (= ai/lean/UM/TestMain.lean `umtest`) on engine/umengine.h + engine/umrun.h.
   umcases start.txt trigger.txt maxTicks : traces like umtest (used by check_cases.py; build with a big box).
   Also: umcases --classify start.txt trigger.txt tmax : one line "code gt" = the run layer's outcome of the manual run. */
#include "engine/umrun.h"
static St *ST;
/* ------------------------------------------------------------------ generic mode (= ai/lean/UM/TestMain.lean `umtest`)
   umflat T start.txt trigger.txt maxTicks : prints, for every run (manual, then one per observer unless `noauto`),
   `RUN label` then one JSON line per tick {"t","oos","blocks","log"} like umtest's trace.json (no phase markers, no sites). */
typedef struct { P3 p; BS b; } PB;
static int dirOf(const char *v) { for (int d = 0; d < 6; d++) if (!strcmp(v, DSTR[d])) return d; return -1; }
static int parseLine(char *l, PB *o) {
  char name[64], *tok, *save; int x = 0, y = 0, z = 0, k = 0;
  char kv[16][2][32]; int nkv = 0;
  for (tok = strtok_r(l, " \t\n", &save); tok; tok = strtok_r(0, " \t\n", &save), k++) {
    if (k == 0) x = atoi(tok); else if (k == 1) y = atoi(tok); else if (k == 2) z = atoi(tok);
    else if (k == 3) snprintf(name, sizeof name, "%s", tok);
    else { char *e = strchr(tok, '='); if (!e || nkv >= 16) continue; *e = 0;
           snprintf(kv[nkv][0], 32, "%s", tok); snprintf(kv[nkv][1], 32, "%s", e + 1); nkv++; }
  }
  if (k < 4) return 0;
#define G(key) ({ const char *r_ = 0; for (int i_ = 0; i_ < nkv; i_++) if (!strcmp(kv[i_][0], key)) r_ = kv[i_][1]; \
                  if (!r_) { fprintf(stderr, "missing %s for %s\n", key, name); exit(2); } r_; })
#define BB(key) (!strcmp(G(key), "1"))
#define DD() ({ int d_ = dirOf(G("facing")); if (d_ < 0) { fprintf(stderr, "bad facing\n"); exit(2); } d_; })
  P3 p = {x, y, z}; BS b;
  if (!strcmp(name, "air")) b = AIR;
  else if (!strcmp(name, "sandstone")) b = T_SAND;
  else if (!strcmp(name, "glass")) b = T_GLASS;
  else if (!strcmp(name, "redstone_block")) b = RSB;
  else if (!strcmp(name, "slime_block")) b = T_SLIME;
  else if (!strcmp(name, "honey_block")) b = T_HONEY;
  else if (!strcmp(name, "cyan_glazed_terracotta")) b = mk(T_TERRA, DD(), 0, 0, 0);
  else if (!strcmp(name, "observer")) b = OBS(DD(), BB("powered"));
  else if (!strcmp(name, "note_block")) {
    const char *in = G("instrument"); int i = -1;
    for (int j = 0; j < 5; j++) if (!strcmp(in, ISTR[j])) i = j;
    if (i < 0) { fprintf(stderr, "UNSUPPORTED instrument %s (prototype keeps harp/basedrum/hat/bass only)\n", in); exit(3); }
    b = NOTE(i, atoi(G("note")), BB("powered"));
  }
  else if (!strcmp(name, "redstone_lamp")) b = LAMP(BB("lit"));
  else if (!strcmp(name, "piston")) b = PISTON(BB("sticky"), DD(), BB("extended"));
  else if (!strcmp(name, "piston_head")) b = HEAD(BB("sticky"), DD(), BB("short"));
  else if (!strcmp(name, "iron_trapdoor")) b = TRAP(DD(), !strcmp(G("half"), "top"), BB("open"), BB("powered"));
  /* Core_extended blocks (waterlogged is always false: no fluids, C5) */
  else if (!strcmp(name, "sand")) b = FSAND;
  else if (!strcmp(name, "anvil")) b = ANVIL(DD());
  else if (!strcmp(name, "oak_slab")) { int t = -1; for (int j = 0; j < 3; j++) if (!strcmp(G("type"), SLSTR[j])) t = j;
    if (t < 0) { fprintf(stderr, "bad slab type\n"); exit(2); } b = SLAB(t); }
  else if (!strcmp(name, "oak_fence_gate")) b = GATE(DD(), BB("open"), BB("powered"), BB("in_wall"));
  else if (!strcmp(name, "cobblestone_wall")) {   /* 1.15: boolean sides; the 26.3 words none | low | tall are accepted (none = false, low / tall = true) */
    int v[4]; const char *k[4] = {"north", "east", "south", "west"};
    for (int j = 0; j < 4; j++) { const char *g = G(k[j]); v[j] = !strcmp(g, "none") || !strcmp(g, "false") || !strcmp(g, "0") ? 0 : !strcmp(g, "low") || !strcmp(g, "tall") || !strcmp(g, "true") || !strcmp(g, "1") ? 1 : -1;
      if (v[j] < 0) { fprintf(stderr, "bad wall side\n"); exit(2); } }
    b = WALL(BB("up"), v[0], v[1], v[2], v[3]);
  }
  else if (!strcmp(name, "rail") || !strcmp(name, "powered_rail") || !strcmp(name, "activator_rail") || !strcmp(name, "detector_rail")) {
    int t = !strcmp(name, "rail") ? T_RAIL : !strcmp(name, "powered_rail") ? T_PRAIL : !strcmp(name, "activator_rail") ? T_ARAIL : T_DRAIL;
    int sh = -1; for (int j = 0; j < (t == T_RAIL ? 10 : 6); j++) if (!strcmp(G("shape"), RSSTR[j])) sh = j;
    if (sh < 0) { fprintf(stderr, "bad rail shape\n"); exit(2); }
    b = RAILB(t, sh, t == T_RAIL ? 0 : BB("powered"));
  }
  /* Core_tnt blocks (tnt: unstable=false only; coral fan / leaves: waterlogged=false, C5) */
  else if (!strcmp(name, "tnt")) b = TNTB;
  else if (!strcmp(name, "obsidian")) b = OBSIDIAN;
  else if (!strcmp(name, "dead_tube_coral_fan")) b = CORAL;
  else if (!strcmp(name, "oak_leaves")) { int d = atoi(G("distance")); if (d < 1 || d > 7) { fprintf(stderr, "bad leaves distance\n"); exit(2); } b = LEAVES(d, BB("persistent")); }
  else { fprintf(stderr, "unsupported block %s\n", name); exit(2); }
  o->p = p; o->b = b;
  return 1;
}
/* Core_entities: initial entities, start.txt lines (doubles; created in file order after the blocks, silently like the blocks):
     entity falling_block x y z <block> [key=value...] vx vy vz          (the block as in the block lines)
     entity minecart|chest_minecart|hopper_minecart|furnace_minecart x y z vx vy vz [yrot=F] [flipped=0|1] [onground=0|1]
            [enabled=0|1] [fuel=N] [push=PX,PZ] [slots=ITEM*COUNT,ITEM*COUNT,,...]
   minecart state = NBT after load: yrot = Rotation[0] (float), flipped = FlippedRotation, hopper enabled (default 1),
   furnace Fuel / PushX / PushZ (push y = 0), slots from slot 0 (empty entries = empty slots; ITEM from ument.h ITEMS, count
   1..max stack). No loot tables, no passengers. */
typedef struct { double p[3], v[3], push[3]; BS b; int type, flipped, onGround, enabled, fuel, fuse; float yRot; uint8_t kind[MC_SLOTS], cnt[MC_SLOTS]; } IE;
static IE INITE[256]; static int NINITE;
static const char *ETNAME[] = {"none", "falling_block", "minecart", "chest_minecart", "hopper_minecart", "furnace_minecart", "primed_tnt"};
static int parseCart(IE *e, char **tok, int k) {
  if (k < 8) { fprintf(stderr, "bad minecart line (need: entity TYPE x y z vx vy vz [k=v..])\n"); exit(2); }
  for (int a = 0; a < 3; a++) { e->p[a] = strtod(tok[2 + a], 0); e->v[a] = strtod(tok[5 + a], 0); }
  e->enabled = 1;
  for (int i = 8; i < k; i++) {
    char *q = tok[i], *v = strchr(q, '='); if (!v) { fprintf(stderr, "bad minecart option %s\n", q); exit(2); } *v++ = 0;
    if (!strcmp(q, "yrot")) e->yRot = strtof(v, 0);
    else if (!strcmp(q, "flipped")) e->flipped = atoi(v) != 0;
    else if (!strcmp(q, "onground")) e->onGround = atoi(v) != 0;
    else if (!strcmp(q, "enabled")) e->enabled = atoi(v) != 0;
    else if (!strcmp(q, "fuel")) e->fuel = atoi(v);
    else if (!strcmp(q, "push")) { char *c = strchr(v, ','); if (!c) { fprintf(stderr, "push=PX,PZ\n"); exit(2); } e->push[0] = strtod(v, 0); e->push[2] = strtod(c + 1, 0); }
    else if (!strcmp(q, "slots")) {
      int size = e->type == ET_CHEST_MC ? 27 : e->type == ET_HOPPER_MC ? 5 : 0, sl = 0;
      for (char *p = v; ; sl++) {
        char *c = strchr(p, ','); if (c) *c = 0;
        if (*p) {
          char *st = strchr(p, '*'); int cnt = st ? atoi(st + 1) : 1; if (st) *st = 0;
          int kd = 0; for (int j = 1; j < NITEMS; j++) if (!strcmp(ITEMS[j].name, p)) kd = j;
          if (!kd || sl >= size || cnt < 1 || cnt > ITEMS[kd].maxStack) { fprintf(stderr, "bad slot %d: %s*%d (container size %d)\n", sl, p, cnt, size); exit(2); }
          e->kind[sl] = (uint8_t)kd; e->cnt[sl] = (uint8_t)cnt;
        }
        if (!c) break;
        p = c + 1;
      }
    } else { fprintf(stderr, "unknown minecart option %s\n", q); exit(2); }
  }
  return 1;
}
static int parseEntity(char *l) {
  char *tok[64]; int k = 0; char *save;
  for (char *t = strtok_r(l, " \t\n\r", &save); t && k < 64; t = strtok_r(0, " \t\n\r", &save)) tok[k++] = t;
  if (NINITE >= 256) { fprintf(stderr, "too many entities\n"); exit(2); }
  IE *e = &INITE[NINITE]; memset(e, 0, sizeof *e);
  for (int t = ET_MINECART; t <= ET_FURNACE_MC; t++) if (k > 1 && !strcmp(tok[1], ETNAME[t])) { e->type = t; parseCart(e, tok, k); NINITE++; return 1; }
  if (k > 1 && !strcmp(tok[1], "primed_tnt")) {   /* Core_tnt: entity primed_tnt x y z vx vy vz [fuse=N] (default 80) */
    if (k < 8) { fprintf(stderr, "bad primed_tnt line (need: entity primed_tnt x y z vx vy vz [fuse=N])\n"); exit(2); }
    e->type = ET_TNT; e->fuse = 80;
    for (int a = 0; a < 3; a++) { e->p[a] = strtod(tok[2 + a], 0); e->v[a] = strtod(tok[5 + a], 0); }
    for (int i = 8; i < k; i++) { if (!strncmp(tok[i], "fuse=", 5)) e->fuse = atoi(tok[i] + 5); else if (!strncmp(tok[i], "onground=", 9)) e->onGround = atoi(tok[i] + 9) != 0; else { fprintf(stderr, "unknown primed_tnt option %s\n", tok[i]); exit(2); } }
    NINITE++; return 1;
  }
  if (k < 9 || strcmp(tok[1], "falling_block")) { fprintf(stderr, "bad entity line (need: entity falling_block x y z block [k=v..] vx vy vz, or a minecart line)\n"); exit(2); }
  e->type = ET_FALLING;
  for (int a = 0; a < 3; a++) { e->p[a] = strtod(tok[2 + a], 0); e->v[a] = strtod(tok[k - 3 + a], 0); }
  char bl[512] = "0 0 0"; for (int i = 5; i < k - 3; i++) { strcat(bl, " "); strcat(bl, tok[i]); }
  PB pb; if (!parseLine(bl, &pb)) return 0;
  e->b = pb.b; NINITE++;
  return 1;
}
static PB *readWorld(const char *f, int *n) {
  FILE *fp = fopen(f, "r"); if (!fp) { perror(f); exit(2); }
  PB *w = malloc(sizeof(PB) * 100000); *n = 0; char l[512];
  NINITE = 0;
  while (fgets(l, sizeof l, fp)) {
    char *q = l; while (*q == ' ' || *q == '\t') q++;
    if (*q == '\n' || *q == 0 || *q == '#') continue;
    if (!strncmp(q, "entity ", 7)) { if (!parseEntity(q)) exit(2); continue; }
    PB e; if (parseLine(q, &e) && !isAirB(e.b)) w[(*n)++] = e;
  }
  fclose(fp); return w;
}
/* the initial entities (FallingBlockEntity state as after its constructor + setDeltaMovement; time 0) */
static void addInitEntities(St *s) {
  for (int i = 0; i < NINITE; i++) {
    Ent *e = entNew(s, INITE[i].type);
    e->bs = INITE[i].b;
    entSetPos(s, e, INITE[i].p[0], INITE[i].p[1], INITE[i].p[2]);
    memcpy(e->v, INITE[i].v, sizeof e->v); memcpy(e->old, e->p, sizeof e->old);
    if (e->type == ET_FALLING && TY(e->bs) == T_ANVIL) { e->hurt = 1; e->fdPer = 2.0f; e->fdMax = 40; }
    if (e->type == ET_TNT) { e->fuse = INITE[i].fuse; e->onGround = (uint8_t)INITE[i].onGround; }
    if (isCart(e)) {
      const IE *c = &INITE[i];
      e->yRot = c->yRot; e->flipped = (uint8_t)c->flipped; e->onGround = (uint8_t)c->onGround; e->enabled = (uint8_t)c->enabled;
      e->fuel = c->fuel; memcpy(e->push, c->push, sizeof e->push);
      memcpy(e->invKind, c->kind, sizeof e->invKind); memcpy(e->invCnt, c->cnt, sizeof e->invCnt);
    }
    entAdd(s, e);
  }
}
/* bounds of the start (blocks + entity block positions) for centring the box */
static void startBounds(PB *init, int ni, PB *trig, int nt, long *mn, long *mx) {
  for (int a = 0; a < 3; a++) { mn[a] = 1L << 30; mx[a] = -(1L << 30); }
  for (int i = 0; i < ni + nt + NINITE; i++) {
    long c[3];
    if (i < ni + nt) { P3 p = i < ni ? init[i].p : trig[i - ni].p; c[0] = p.x; c[1] = p.y; c[2] = p.z; }
    else for (int a = 0; a < 3; a++) c[a] = (long)floor(INITE[i - ni - nt].p[a]);
    for (int a = 0; a < 3; a++) { if (c[a] < mn[a]) mn[a] = c[a]; if (c[a] > mx[a]) mx[a] = c[a]; }
  }
  if (ni + nt + NINITE == 0) for (int a = 0; a < 3; a++) mn[a] = mx[a] = 0;
}
static void printTick(St *s, int t, const char *oos) {
  printf("{\"t\":%d,\"oos\":%s,\"blocks\":[", t, oos ? oos : "null");
  int first = 1; char b[96];
  for (int i = 0; i < s->ntl; i++) {
    int ci = s->tlist[i]; BS v = s->cell[ci].bs;
    if (isAirB(v)) continue;
    bsStr(v, b);
    printf("%s[%ld,%ld,%ld,\"%s\"]", first ? "" : ",", ci % BX + (long)s->ox, ci / (BX * BZ) + (long)s->oy,
           (ci / BX) % BZ + (long)s->oz, b);
    first = 0;
  }
  printf("]");
  if (s->nlive) {   /* Core_entities: only when there are entities (traces of entity-free runs stay byte-identical) */
    printf(",\"entities\":[");
    for (int i = 0, f = 1; i < s->nent; i++) { const Ent *e = &s->ents[i]; if (e->removed) continue;
      if (e->type == ET_FALLING) {
        bsStr(e->bs, b);
        printf("%s[%d,\"falling_block\",%.17g,%.17g,%.17g,\"%s\",%.17g,%.17g,%.17g,%d,%s,%.17g]", f ? "" : ",", e->id, e->p[0], e->p[1], e->p[2], b,
               e->v[0], e->v[1], e->v[2], e->time, TF(e->onGround), e->fallDistance);
      } else if (e->type == ET_TNT) {   /* Core_tnt: [id, "primed_tnt", x, y, z, vx, vy, vz, onGround, fallDistance, fuse] */
        printf("%s[%d,\"primed_tnt\",%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%s,%.17g,%d]", f ? "" : ",", e->id, e->p[0], e->p[1], e->p[2],
               e->v[0], e->v[1], e->v[2], TF(e->onGround), e->fallDistance, e->fuse);
      } else {   /* [id, type, x, y, z, vx, vy, vz, onGround, fallDistance, yRot, flipped, {type-specific}] */
        printf("%s[%d,\"%s\",%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%s,%.17g,%.9g,%s,{", f ? "" : ",", e->id, ETNAME[e->type], e->p[0], e->p[1], e->p[2],
               e->v[0], e->v[1], e->v[2], TF(e->onGround), e->fallDistance, (double)e->yRot, TF(e->flipped));
        if (e->type == ET_FURNACE_MC) printf("\"fuel\":%d,\"push\":[%.17g,%.17g,%.17g]", e->fuel, e->push[0], e->push[1], e->push[2]);
        if (e->type == ET_HOPPER_MC) printf("\"enabled\":%s,", TF(e->enabled));
        if (mcSize(e)) {
          printf("\"signal\":%d,\"slots\":\"", mcSignal(e));
          for (int j = 0; j < mcSize(e); j++) { if (j) printf(","); if (e->invCnt[j]) printf("%s*%d", ITEMS[e->invKind[j]].name, e->invCnt[j]); }
          printf("\"");
        }
        printf("}]");
      }
      f = 0; }
    printf("]");
  }
  printf(",\"log\":[%s]}\n", LBn ? LB : "");
  LBn = 0; if (LB) LB[0] = 0;
}
static void genericRun(const char *label, PB *init, int ni, PB *trig, int nt, P3 *fires, int nf, P3 *bumps, int nb,
                       P3 *pulse, int np, int m) {
  St *s = ST;
  long mn[3], mxv[3]; startBounds(init, ni, trig, nt, mn, mxv);
  LOGON = 0; LBn = 0;
  printf("RUN %s\n", label);
  volatile int t = 0;
  int code = setjmp(s->jb);
  if (code) { LOGON = 0; printTick(s, t, code == 253 ? "\"abort-oos\"" : "\"abort-box\""); return; }
  resetSt(s, (mn[0] + mxv[0]) / 2 - BX / 2, (mn[1] + mxv[1]) / 2 - BY / 2, (mn[2] + mxv[2]) / 2 - BZ / 2);
  for (int i = 0; i < ni; i++) { Pos q = toIx(s, init[i].p); if (cget(s, q)->bs == AIR) writeCell(s, q, init[i].b); }  /* St.ofList: first wins */
  addInitEntities(s);
  LOGON = 1;
  for (int i = 0; i < nt; i++) setBlock(s, NF, toIx(s, trig[i].p), trig[i].b, 3, 512);      /* poke */
  for (int i = 0; i < nf; i++) scheduleTick(s, toIx(s, fires[i]), T_OBS, 2);
  for (int i = 0; i < nb; i++) { Pos bp_ = toIx(s, bumps[i]); neighborChanged(s, NF, get(s, bp_), bp_, T_AIR, 0); }           /* bump */
  printTick(s, 0, 0);
  for (; t < m;) {
    serverTick(s, NF);
    if (t == 0) { LOGON = 0; char *keep = LB ? strdup(LB) : 0; size_t kn = LBn;
      for (int i = 0; i < np; i++) setBlock(s, NF, toIx(s, pulse[i]), AIR, 3, 512);
      if (keep) { strcpy(LB, keep); free(keep); } LBn = kn; LOGON = 1; }
    t = t + 1;
    printTick(s, t, 0);
  }
}
static int genericMain(const char *sf, const char *tf, int m) {
  NF = 100000;
  int ni; PB *init = readWorld(sf, &ni);
  PB trig[256]; int nt = 0; P3 fires[256], bumps[256], pulse[256]; int nf = 0, nb = 0, np = 0, autoObs = 1;
  FILE *fp = fopen(tf, "r"); if (!fp) { perror(tf); return 2; }
  char l[512];
  while (fgets(l, sizeof l, fp)) {
    char *q = l; while (*q == ' ' || *q == '\t') q++;
    q[strcspn(q, "\r\n")] = 0;
    if (!*q || *q == '#') continue;
    P3 p;
    if (!strncmp(q, "poke ", 5)) { if (!parseLine(q + 5, &trig[nt])) return 2; nt++; }
    else if (sscanf(q, "pulse %d %d %d", &p.x, &p.y, &p.z) == 3) { PB e = {p, RSB}; trig[nt++] = e; pulse[np++] = p; }
    else if (!strcmp(q, "noauto")) autoObs = 0;
    else if (sscanf(q, "fire %d %d %d", &p.x, &p.y, &p.z) == 3) fires[nf++] = p;
    else if (sscanf(q, "update %d %d %d", &p.x, &p.y, &p.z) == 3) bumps[nb++] = p;
    else { fprintf(stderr, "ERROR bad trigger %s\n", q); return 2; }
  }
  fclose(fp);
  int nobs = 0; for (int i = 0; i < ni; i++) if (autoObs && TY(init[i].b) == T_OBS) nobs++;
  double t0 = now();
  if (nt || nf || nb || !nobs) genericRun("manual", init, ni, trig, nt, fires, nf, bumps, nb, pulse, np, m);
  for (int i = 0; i < ni && autoObs; i++) if (TY(init[i].b) == T_OBS) {
    char lab[96]; sprintf(lab, "observer %d %d %d", init[i].p.x, init[i].p.y, init[i].p.z);
    genericRun(lab, init, ni, 0, 0, &init[i].p, 1, 0, 0, 0, 0, m);
  }
  fprintf(stderr, "umflat generic: %.3f s\n", now() - t0);
  return 0;
}
/* outcome of the manual run of a test case with the run layer (um_classify): checks that drivers agree with traces */
static int classifyMain(const char *sf, const char *tf, int tmax) {
  NF = 64;   /* like umbrute: fuel of the brute-force searches */
  int ni; PB *init = readWorld(sf, &ni);
  P3 bumps[256], pulse[256]; PB trig[256]; int nb = 0, np = 0, nt = 0;
  FILE *fp = fopen(tf, "r"); if (!fp) { perror(tf); return 2; }
  char l[512];
  while (fgets(l, sizeof l, fp)) {
    char *q = l; q[strcspn(q, "\r\n")] = 0; P3 p;
    if (sscanf(q, "update %d %d %d", &p.x, &p.y, &p.z) == 3) bumps[nb++] = p;
    else if (sscanf(q, "pulse %d %d %d", &p.x, &p.y, &p.z) == 3) { PB e = {p, RSB}; trig[nt++] = e; pulse[np++] = p; }
    else if (!strncmp(q, "poke ", 5)) { if (!parseLine(q + 5, &trig[nt])) return 2; nt++; }
  }
  fclose(fp);
  long mn[3], mx[3]; startBounds(init, ni, 0, 0, mn, mx);
  St *s = ST; volatile int n = 1;
  int code = setjmp(s->jb);
  if (!code) {
    um_reset(s, (mn[0] + mx[0]) / 2 - BX / 2, (mn[1] + mx[1]) / 2 - BY / 2, (mn[2] + mx[2]) / 2 - BZ / 2);
    for (int i = 0; i < ni; i++) { Pos q = toIx(s, init[i].p); if (cget(s, q)->bs == AIR) writeCell(s, q, init[i].b); }
    addInitEntities(s);
    for (int i = 0; i < nt; i++) setBlock(s, NF, toIx(s, trig[i].p), trig[i].b, 3, 512);
    for (int i = 0; i < nb; i++) { Pos bp_ = toIx(s, bumps[i]); neighborChanged(s, NF, get(s, bp_), bp_, T_AIR, 0); }
    serverTick(s, NF);
    for (int i = 0; i < np; i++) setBlock(s, NF, toIx(s, pulse[i]), AIR, 3, 512);
    code = um_classify(s, tmax, &n, 0, 0);
  }
  printf("%d %d\n", code, n);
  return 0;
}
int main(int argc, char **argv) {
  ST = calloc(1, sizeof(St));
  for (long i = 0; i < NCELL; i++) ST->cell[i] = AIRCELL;
  if (argc == 5 && !strcmp(argv[1], "T")) { argv++; argc--; }   /* umflat-compatible: umcases T start trigger m */
  if (argc == 5 && !strcmp(argv[1], "--classify")) return classifyMain(argv[2], argv[3], atoi(argv[4]));
  if (argc != 4) { fprintf(stderr, "usage: umcases start.txt trigger.txt maxTicks | umcases --classify start.txt trigger.txt tmax\n"); return 2; }
  return genericMain(argv[1], argv[2], atoi(argv[3]));
}
