/* mc115_core_tnt.c: fmdb's C entry point into the MC1.15/Core_tnt engine (vendor/engines/dryhb-1.15.2/upstream). fmdb code; the
   upstream files are preserved. build.rs applies ignore-anvil-damage.patch to the compiled header copies.
   It is alright to ignore landing damage and anvil wear for now while measuring machine movement.

   The engine's own `umcases --classify` prints only an outcome code and a tick count. fmdb also needs where the repeating
   cycle starts and how far the machine moved, so this file re-runs the engine's outcome loop (um_classify in umrun.h,
   same steps, same snapshots) and records those two values.

   The driver source is included whole (with its main renamed) to reuse its start-line parser (`parseLine`), world bounds
   (`startBounds`) and the engine state `ST`. Compiled by build.rs with the same box and flags as the engine's build.sh
   (-DBX/-DBY/-DBZ=192, -ffp-contract=off). Not thread-safe: the engine state is global (the Rust side serialises calls). */
#include "../../compat.h"
#include <stdint.h>
#include <string.h>
#define main mc115_driver_main
#include "drv_cases.c"
#undef main
#include "../../starting-sequence.h"

typedef struct {
    int32_t code;   /* outcome code, see the engine README: 0..240 dead, 250 flying, 251 in place, 252 undecided, 253, 254 */
    int32_t gt;     /* game tick counter when the outcome was decided (1 = after the trigger tick) */
    int32_t start;  /* gt of the earlier snapshot the state repeated (250 and 251 only) */
    int32_t x, y, z; /* translation between the two snapshots (250 and 251 only) */
    int32_t complete; /* 250 only: some snapshot of the cycle holds the machine's original material (see mc115_body) */
    int32_t push;     /* most blocks moved by one piston push or pull during the run (see mc115_tick) */
    char error[256];
} FmdbMc115Trial;

/* Push measurement. Upstream reports the largest number of blocks one piston move carried ("minimal push limit": the push
   limit the machine needs). The engine does not report it, so this file runs serverTick's phases itself (same order, same
   calls) with a block-event loop that counts, after every event, the moving blocks that event created. The piston's own
   head or arm entity (source) is not a pushed block. */
static int mc115_push;
static void mc115_count_moved(St *s, int before) {
    int moved = 0;
    for (int i = before; i < s->nbes; i++) moved += !s->bes[i].source;
    if (moved > mc115_push) mc115_push = moved;
}
static void mc115_events(St *s, int n) {
    int previous_handling = s->handling;
    s->handling = 1;
    for (int budget = n; s->nev > 0;) {   /* runBlockEvents */
        if (budget-- == 0) OOS(s);
        BEvent e = s->ev[0];
        memmove(s->ev, s->ev + 1, sizeof(BEvent) * (s->nev - 1)); s->nev--;
        BS st = get(s, e.pos);
        int before = s->nbes;
        if (btype(st) == e.type) triggerEvent(s, budget, st, e.pos, e.b0, e.b1);
        mc115_count_moved(s, before);
    }
    s->handling = previous_handling;
}
static void mc115_tick(St *s, int n) {
    s->handling = 1; s->gameTime++;
    blockTicksPhase(s, n);
    mc115_events(s, n);
    s->handling = 0;
    if (s->nent) entityPhase(s, n);
    tickBlockEntities(s, n);
    if (s->nent != s->nlive) entCompact(s);
}

/* The machine's body as upstream's bodySignature defines it, so a moving cycle only counts when the machine itself survives:
   a hash over every block, ignoring operating state (extended, powered, open, lit), skipping piston heads, and counting the
   block a moving piston carries. */
static uint64_t mc115_fnv(uint64_t h, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) h = (h ^ (uint8_t)s[i]) * 1099511628211ull;
    return h;
}
static uint64_t mc115_block_hash(const char *str) {
    static const struct { const char *block, *keys; } ignored[] = {
        {"piston", ",extended,"}, {"sticky_piston", ",extended,"}, {"observer", ",powered,"}, {"powered_rail", ",powered,"},
        {"activator_rail", ",powered,"}, {"detector_rail", ",powered,"}, {"iron_trapdoor", ",open,powered,"},
        {"oak_fence_gate", ",open,powered,"}, {"redstone_lamp", ",lit,"},
        {"cobblestone_wall", ",up,north,east,south,west,"}};
    const char *bracket = strchr(str, '[');
    size_t name_len = bracket ? (size_t)(bracket - str) : strlen(str);
    const char *drop = "";
    for (size_t i = 0; i < sizeof ignored / sizeof *ignored; i++)
        if (strlen(ignored[i].block) == name_len && !strncmp(ignored[i].block, str, name_len)) drop = ignored[i].keys;
    uint64_t h = mc115_fnv(14695981039346656037ull, str, name_len);
    if (!bracket) return h;
    for (const char *p = bracket + 1; *p && *p != ']';) {
        const char *end = p;
        while (*end && *end != ',' && *end != ']') end++;
        const char *eq = memchr(p, '=', (size_t)(end - p));
        char key[40];
        size_t key_len = eq ? (size_t)(eq - p) : (size_t)(end - p);
        if (key_len < sizeof key - 2) {
            key[0] = ','; memcpy(key + 1, p, key_len); key[key_len + 1] = ','; key[key_len + 2] = 0;
            if (!strstr(drop, key)) h = mc115_fnv(h, p, (size_t)(end - p) + 1);
        }
        p = *end == ',' ? end + 1 : end;
    }
    return h;
}
static uint64_t mc115_body(St *s) {
    uint64_t sum = 0;
    for (int i = 0; i < s->ntl; i++) {
        int ci = s->tlist[i];
        BS bs = s->cell[ci].bs;
        if (isAirB(bs)) continue;
        if (TY(bs) == T_MOVING) {
            int id = s->cell[ci].be;
            if (id < 0 || s->bes[id].removed) continue;
            bs = s->bes[id].moved;
        }
        if (isAirB(bs) || TY(bs) == T_HEAD || TY(bs) == T_MOVING) continue;
        char text[128];
        bsStr(bs, text);
        sum += mc115_block_hash(text);
    }
    return sum;
}

static void mc115_apply_sequence(St *s, unsigned tick) {
    while (fmdb_sequence_next < fmdb_sequence_count && fmdb_sequence[fmdb_sequence_next].tick == tick) {
        FmdbSequenceEvent *e = &fmdb_sequence[fmdb_sequence_next++];
        Pos p = toIx(s, e->p);
        if (e->kind == 0) {
            BS st = get(s, p);
            if (TY(st) == T_OBS) { if (!B1(st) && !hasTick(s, p, T_OBS)) scheduleTick(s, p, T_OBS, 2); }
            else neighborChanged(s, NF, st, p, T_AIR, 0);
        } else {
            fmdb_sequence_set_power(p, e->kind == 3 ? 1 : e->kind);
            neighborChanged(s, NF, get(s, p), p, T_RSB, 0);
            updateNeighborsAt(s, NF, p, T_RSB);
            if (e->kind == 3) {
                mc115_events(s, NF);
                fmdb_sequence_set_power(p, 2);
                neighborChanged(s, NF, get(s, p), p, T_RSB, 0);
                updateNeighborsAt(s, NF, p, T_RSB);
                mc115_events(s, NF);
            }
        }
    }
}

/* um_classify (umrun.h) with the extra outputs. Any change here must stay in step with that function. */
static int mc115_classify(St *s, int tmax, volatile int *n, uint64_t original, int *start, P3 *shift, int *complete) {
    static Snap hist[1024];
    static int hist_gt[1024];
    static char hist_body[1024];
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
                *complete = 0;
                for (int j = i; j < nh; j++) *complete |= hist_body[j];
                shift->x = a.base.x - hist[i].base.x;
                shift->y = a.base.y - hist[i].base.y;
                shift->z = a.base.z - hist[i].base.z;
                return shift->x == 0 && shift->y == 0 && shift->z == 0 ? 251 : 250;
            }
            if (nh >= 1024) return 254;
            cuse += a.nc; tuse += a.nt; euse += a.ne;
            hist_gt[nh] = *n;
            hist_body[nh] = mc115_body(s) == original;
            hist[nh++] = a;
        }
        mc115_tick(s, NF);
        *n = *n + 1;
    }
    return 252;
}

/* start_lines: newline-separated block and entity lines (the umcases start.txt syntax).
   kind 0: block update at (tx,ty,tz) (pistons); kind 1: observer tick scheduled in 2 gt (observers);
   kind 2: upstream's starting power pulse on a piston: it extends as if powered (the engine's own extend step: push the
   blocks, set the base extended), and after the first tick the pulse is over: the piston is checked on real power alone. */
void fmdb_mc115_trial(const char *start_lines, int32_t kind, int32_t tx, int32_t ty, int32_t tz, uint32_t max_ticks,
                      FmdbMc115Trial *r) {
    memset(r, 0, sizeof *r);
    fmdb_sequence_count = fmdb_sequence_next = fmdb_power_count = 0;
    if (!ST) {
        ST = calloc(1, sizeof(St));
        for (long i = 0; i < NCELL; i++) ST->cell[i] = AIRCELL;
    }
    NF = 100000;  /* engine fuel of the generic run (umcases), not the 64 of the brute-force searches */
    NINITE = 0;
    mc115_push = 0;
    static PB init[100000];
    static struct { int time, hurt, cancel; double fall; } entity_state[256];
    memset(entity_state, 0, sizeof entity_state);
    int ni = 0;
    char *copy = strdup(start_lines);
    char *save = 0;
    for (char *line = strtok_r(copy, "\n", &save); line; line = strtok_r(0, "\n", &save)) {
        if (!strncmp(line, "fmdb_start ", 11)) {
            if (!fmdb_sequence_parse(line)) { free(copy); r->code = 254; return; }
            continue;
        }
        if (!strncmp(line, "entity ", 7)) { parseEntity(line); continue; }
        if (!strncmp(line, "fmdb_entity ", 12) && NINITE > 0) {
            int i = NINITE - 1;
            sscanf(line + 12, "%d %lf %d %d", &entity_state[i].time, &entity_state[i].fall, &entity_state[i].hurt, &entity_state[i].cancel);
            continue;
        }
        PB e;
        if (parseLine(line, &e) && !isAirB(e.b)) {
            if (ni == 100000) { free(copy); r->code = 254; snprintf(r->error, sizeof r->error, "more than 100000 blocks"); return; }
            init[ni++] = e;
        }
    }
    free(copy);
    long mn[3], mx[3];
    PB triggers[512];
    triggers[0] = (PB){{tx, ty, tz}, AIR};
    int trigger_count = 1;
    if (kind == 3) {
        trigger_count = fmdb_sequence_count;
        for (int i = 0; i < trigger_count; i++) triggers[i] = (PB){fmdb_sequence[i].p, AIR};
    }
    startBounds(init, ni, triggers, trigger_count, mn, mx);
    St *s = ST;
    volatile int n = 1;
    int start = 0, complete = 0;
    P3 shift = {0, 0, 0};
    uint64_t original = 0;
    int code = setjmp(s->jb);
    if (!code) {
        um_reset(s, (mn[0] + mx[0]) / 2 - BX / 2, (mn[1] + mx[1]) / 2 - BY / 2, (mn[2] + mx[2]) / 2 - BZ / 2);
        for (int i = 0; i < ni; i++) { Pos q = toIx(s, init[i].p); if (cget(s, q)->bs == AIR) writeCell(s, q, init[i].b); }
        addInitEntities(s);
        for (int i = 0; i < NINITE; i++) {
            s->ents[i].time = entity_state[i].time;
            s->ents[i].fallDistance = entity_state[i].fall;
            s->ents[i].hurt = (uint8_t)entity_state[i].hurt;
            s->ents[i].cancelDrop = (uint8_t)entity_state[i].cancel;
        }
        original = mc115_body(s);
        Pos t = toIx(s, triggers[0].p);
        if (kind == 3) {
            n = 0;
            unsigned end = fmdb_sequence[fmdb_sequence_count - 1].tick;
            for (unsigned tick = 0; tick <= end; tick++) {
                mc115_apply_sequence(s, tick);
                if (tick < end) { mc115_tick(s, NF); n++; }
            }
        } else if (kind == 0) neighborChanged(s, NF, get(s, t), t, T_AIR, 0);
        else if (kind == 1) scheduleTick(s, t, T_OBS, 2);
        else {
            BS st = get(s, t);
            if (TY(st) != T_PISTON) { r->code = 254; snprintf(r->error, sizeof r->error, "pulse trigger is not a piston"); return; }
            int sticky = B2(st), dir = FA(st);
            int before = s->nbes;
            if (moveBlocks(s, NF, t, dir, sticky, 1)) setBlock(s, NF, t, PISTON(sticky, dir, 1), 67, 512);
            mc115_count_moved(s, before);
        }
        if (kind != 3) mc115_tick(s, NF);
        if (kind == 2) { BS st = get(s, t); if (TY(st) == T_PISTON) checkIfExtend(s, NF, t, st); }
        code = mc115_classify(s, (int)max_ticks - (kind == 3 ? n : 0), &n, original, &start, &shift, &complete);
    }
    r->code = code; r->gt = n; r->start = start; r->complete = complete; r->push = mc115_push; r->x = shift.x; r->y = shift.y; r->z = shift.z;
    if (code == 253) snprintf(r->error, sizeof r->error, "out of the engine's scope");
    if (code == 254) snprintf(r->error, sizeof r->error, "engine box or capacity overflow");
}

#ifdef FMDB_ENGINE_WORKER
/* Persistent process protocol. Each worker owns all of the upstream globals.
   A request is a header followed by exactly `length` bytes of start lines;
   a response is the eight integer result fields and one diagnostic line. */
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif
int main(void) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    char header[160];
    while (fgets(header, sizeof header, stdin)) {
        int kind, tx, ty, tz;
        unsigned ticks;
        size_t length;
        if (sscanf(header, "%d %d %d %d %u %zu", &kind, &tx, &ty, &tz, &ticks, &length) != 6 || length > 32 * 1024 * 1024) return 2;
        char *start = malloc(length + 1);
        if (!start) return 2;
        if (fread(start, 1, length, stdin) != length) { free(start); return 2; }
        start[length] = 0;
        FmdbMc115Trial out;
        fmdb_mc115_trial(start, kind, tx, ty, tz, ticks, &out);
        free(start);
        printf("%d %d %d %d %d %d %d %d\n%s\n", out.code, out.gt, out.start, out.x, out.y, out.z, out.complete, out.push, out.error);
        fflush(stdout);
    }
    return ferror(stdin) ? 2 : 0;
}
#endif
