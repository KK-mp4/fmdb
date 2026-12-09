/* mc263_core_tnt.c: fmdb's C entry point into the MC26.3/Core_tnt engine (ai/engines/MC26.3/Core_tnt/c). fmdb code; the
   engine files are included unchanged.

   The engine's own `umcases --classify` prints only an outcome code and a tick count. fmdb also needs where the repeating
   cycle starts and how far the machine moved, so this file re-runs the engine's outcome loop (um_classify in umrun.h,
   same steps, same snapshots) and records those two values.

   The driver source is included whole (with its main renamed) to reuse its start-line parser (`parseLine`), world bounds
   (`startBounds`) and the engine state `ST`. Compiled by build.rs with the same box and flags as the engine's build.sh
   (-DBX/-DBY/-DBZ=192, -ffp-contract=off). Not thread-safe: the engine state is global (the Rust side serialises calls). */
#include <stdint.h>
#include <string.h>
#define main mc263_driver_main
#include "drv_cases.c"
#undef main

typedef struct {
    int32_t code;   /* outcome code, see the engine README: 0..240 dead, 250 flying, 251 in place, 252 undecided, 253, 254 */
    int32_t gt;     /* game tick counter when the outcome was decided (1 = after the trigger tick) */
    int32_t start;  /* gt of the earlier snapshot the state repeated (250 and 251 only) */
    int32_t x, y, z; /* translation between the two snapshots (250 and 251 only) */
    char error[256];
} FmdbMc263Trial;

/* um_classify (umrun.h) with the two extra outputs. Any change here must stay in step with that function. */
static int mc263_classify(St *s, int tmax, volatile int *n, int *start, P3 *shift) {
    static Snap hist[1024];
    static int hist_gt[1024];
    int nh = 0;
    cuse = tuse = euse = 0;
    for (int it = 0; it < tmax; it++) {
        if (s->nticks == 0 && s->nev == 0 && s->ntickers == 0 && s->npend == 0 && s->nlive == 0) return *n <= 239 ? *n : 240;
        if (s->nev == 0) {
            Snap a;
            if (!takeSnap(s, &a)) return 254;
            for (int i = 0; i < nh; i++) {
                if (hist[i].h != a.h || !snapEq(&a, &hist[i])) continue;
                *start = hist_gt[i];
                shift->x = a.base.x - hist[i].base.x;
                shift->y = a.base.y - hist[i].base.y;
                shift->z = a.base.z - hist[i].base.z;
                return shift->x == 0 && shift->y == 0 && shift->z == 0 ? 251 : 250;
            }
            if (nh >= 1024) return 254;
            cuse += a.nc; tuse += a.nt; euse += a.ne;
            hist_gt[nh] = *n;
            hist[nh++] = a;
        }
        serverTick(s, NF);
        *n = *n + 1;
    }
    return 252;
}

/* start_lines: newline-separated `x y z name key=value ...` lines (the umcases start.txt block syntax, no entities).
   kind 0: block update at (tx,ty,tz) (pistons); kind 1: observer tick scheduled in 2 gt (observers). */
void fmdb_mc263_trial(const char *start_lines, int32_t kind, int32_t tx, int32_t ty, int32_t tz, uint32_t max_ticks,
                      FmdbMc263Trial *r) {
    memset(r, 0, sizeof *r);
    if (!ST) {
        ST = calloc(1, sizeof(St));
        for (long i = 0; i < NCELL; i++) ST->cell[i] = AIRCELL;
    }
    NF = 100000;  /* engine fuel of the generic run (umcases), not the 64 of the brute-force searches */
    NINITE = 0;
    static PB init[100000];
    int ni = 0;
    char *copy = strdup(start_lines);
    char *save = 0;
    for (char *line = strtok_r(copy, "\n", &save); line; line = strtok_r(0, "\n", &save)) {
        PB e;
        if (parseLine(line, &e) && !isAirB(e.b)) {
            if (ni == 100000) { free(copy); r->code = 254; snprintf(r->error, sizeof r->error, "more than 100000 blocks"); return; }
            init[ni++] = e;
        }
    }
    free(copy);
    long mn[3], mx[3];
    PB trig = {{tx, ty, tz}, AIR};
    startBounds(init, ni, &trig, 1, mn, mx);
    St *s = ST;
    volatile int n = 1;
    int start = 0;
    P3 shift = {0, 0, 0};
    int code = setjmp(s->jb);
    if (!code) {
        um_reset(s, (mn[0] + mx[0]) / 2 - BX / 2, (mn[1] + mx[1]) / 2 - BY / 2, (mn[2] + mx[2]) / 2 - BZ / 2);
        for (int i = 0; i < ni; i++) { Pos q = toIx(s, init[i].p); if (cget(s, q)->bs == AIR) writeCell(s, q, init[i].b); }
        Pos t = toIx(s, trig.p);
        if (kind == 0) addAndRun(s, NF, uSimple(t, T_AIR)); else scheduleTick(s, t, T_OBS, 2);
        serverTick(s, NF);
        code = mc263_classify(s, (int)max_ticks, &n, &start, &shift);
    }
    r->code = code; r->gt = n; r->start = start; r->x = shift.x; r->y = shift.y; r->z = shift.z;
    if (code == 253) snprintf(r->error, sizeof r->error, "out of the engine's scope");
    if (code == 254) snprintf(r->error, sizeof r->error, "engine box or capacity overflow");
}
