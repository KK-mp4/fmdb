/* mc18_core_tnt.c: fmdb's build of the MC1.8/Core_tnt test driver (vendor/engines/dryhb-1.8.9/upstream/drv_cases.c). fmdb code; the
   upstream files are preserved. build.rs applies ignore-anvil-damage.patch to the compiled header copies.
   It is alright to ignore landing damage and anvil wear for now while measuring machine movement.

   It behaves like the engine's `umcases start.txt trigger.txt maxTicks` and prints the same trace, plus one line before a
   tick's `T` line when a piston moved blocks during that tick:

       P <n>      the most blocks one piston move carried in the tick that the next `T` line starts

   Upstream reports that number as the "minimal push limit" (the push limit a machine needs). The engine does not report it,
   so serverTick is replaced (by macro, after the engine header is read and before the driver is) with a copy of its phases
   whose block-event loop counts, after every event, the moving-piston tile entities that event created. The piston's own
   head or arm entity (source) is not a pushed block. Compiled by build.rs with -DBX/-DBY/-DBZ=192 and -ffp-contract=off. */
#include "../../compat.h"
#include "engine/umengine.h"
#include "../../starting-sequence.h"
static void fmdb_send_events_counting(St *s, int *most);

static void fmdb_apply_sequence(St *s, unsigned tick, int *most) {
    while (fmdb_sequence_next < fmdb_sequence_count && fmdb_sequence[fmdb_sequence_next].tick == tick) {
        FmdbSequenceEvent *e = &fmdb_sequence[fmdb_sequence_next++];
        Pos p = toIx(s, e->p);
        if (e->kind == 0) {
            neighborChanged(s, p, T_AIR, p);
        } else {
            fmdb_sequence_set_power(p, e->kind == 3 ? 1 : e->kind);
            neighborChanged(s, p, T_RSB, p);
            notifyNeighbors(s, p, T_RSB);
            if (e->kind == 3) {
                fmdb_send_events_counting(s, most);
                fmdb_sequence_set_power(p, 2);
                neighborChanged(s, p, T_RSB, p);
                notifyNeighbors(s, p, T_RSB);
                fmdb_send_events_counting(s, most);
            }
        }
    }
}

/* Preserve saved on-ground state when constructing schematic entities. */
static void fmdb_ent_init(St *s) {
    entInit(s);
    for (int i = 0; i < NEL; i++) {
        s->ents[i].onGround = (uint8_t)atoi(ekv(&ELINES[i], "onground", "0"));
        s->ents[i].fallDistance = (float)atof(ekv(&ELINES[i], "fall_distance", "0"));
        s->ents[i].hurt = (uint8_t)atoi(ekv(&ELINES[i], "hurt", "0"));
        s->ents[i].dontSet = (uint8_t)atoi(ekv(&ELINES[i], "dontset", "0"));
        if (s->ents[i].type == E_FALLING && TY(s->ents[i].tile) == T_ANVIL) {
            const char *facing = ekv(&ELINES[i], "facing", "north");
            for (int d = 0; d < 6; d++) if (!strcmp(facing, DSTR[d])) s->ents[i].tile = mk(T_ANVIL, d, 0, 0, 0);
        }
    }
}
#define entInit(s) fmdb_ent_init(s)

/* Add the state the upstream trace omits but the next tick can read. */
static void fmdb_dump_runtime_state(St *s) {
    entDump(s);
    for (int i = 0; i < s->nent; i++) {
        Ent *e = &s->ents[i];
        int rank = 0;
        for (int j = 0; j < s->nent; j++) rank += s->ents[j].seq < e->seq;
        printf("R %d %d %d %d %d %d %d\n", i, rank, e->cH, e->cV, e->added, e->hurt, e->dontSet);
    }

    /* At tick boundaries only the active buffer can contain events. Keep its order. */
    for (int i = 0; i < s->nev[s->evCur]; i++) {
        const BEv *e = &s->ev[s->evCur][i];
        P3 p = toP3(s, e->pos);
        printf("Q %d %d %d %u %u %u\n", p.x, p.y, p.z,
               (unsigned)e->blk, (unsigned)e->id, (unsigned)e->param);
    }

    /* Bounds are block-local. Emit exact values for types that differ from tick 0. */
    static AABB initial_bounds[NTYPES];
    if (s->totalTime == 0) memcpy(initial_bounds, s->blkBounds, sizeof initial_bounds);
    for (int i = 0; i < NTYPES; i++) {
        const AABB *b = &s->blkBounds[i];
        if (!memcmp(b, &initial_bounds[i], sizeof *b)) continue;
        char bits[6][24];
        for (int axis = 0; axis < 3; axis++) {
            hexd(b->lo[axis], bits[axis]);
            hexd(b->hi[axis], bits[axis + 3]);
        }
        printf("D %d %s %s %s %s %s %s\n", i,
               bits[0], bits[1], bits[2], bits[3], bits[4], bits[5]);
    }
}
#define entDump(s) fmdb_dump_runtime_state(s)

static void fmdb_send_events_counting(St *s, int *most) {
    while (s->nev[s->evCur] > 0) {   /* sendQueuedBlockEvents, with a count after every event */
        int i = s->evCur; s->evCur ^= 1;
        for (int k = 0; k < s->nev[i]; k++) {
            BEv e = s->ev[i][k];
            BS st = get(s, e.pos);
            int before = s->ntes;
            if (TY(st) == e.blk) eventReceived(s, e.pos, st, e.id, e.param);
            int moved = 0;
            for (int j = before; j < s->ntes; j++)
                moved += s->tes[j].kind == TE_PISTON && !s->tes[j].source && TY(s->tes[j].state) != T_HEAD;
            if (moved > *most) *most = moved;
        }
        s->nev[i] = 0;
    }
}
static void fmdb_server_tick(St *s) {
    int most = 0;
    s->depth = 0;
    fmdb_apply_sequence(s, (unsigned)s->totalTime, &most);
    s->totalTime++;
    tickUpdates(s);
    fmdb_send_events_counting(s, &most);
    entityPhase(s);
    tileEntityPhase(s);
    if (most > 0) printf("P %d\n", most);
}
#define serverTick(s) fmdb_server_tick(s)
#define main fmdb_driver_main
#include "drv_cases.c"
#undef main

int main(int argc, char **argv) {
    fmdb_sequence_count = fmdb_sequence_next = fmdb_power_count = 0;
    if (argc == 4) {
        FILE *fp = fopen(argv[2], "r");
        if (!fp) return 2;
        char line[8192];
        while (fgets(line, sizeof line, fp)) {
            if (!strncmp(line, "#fmdb_start ", 12) && !fmdb_sequence_parse(line + 1)) { fclose(fp); return 2; }
        }
        fclose(fp);
    }
    return fmdb_driver_main(argc, argv);
}
