/* mc112_core_tnt.c: fmdb's build of the MC1.12/Core_tnt test driver (vendor/engines/dryhb-1.12.2/upstream/drv_cases.c). fmdb code; the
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

/* Include runtime flags and section-entry order absent from the upstream text dump. */
static void fmdb_ent_dump(St *s) {
    entDump(s);
    for (int i = 0; i < s->nent; i++) {
        Ent *e = &s->ents[i];
        int rank = 0;
        for (int j = 0; j < s->nent; j++) rank += s->ents[j].seq < e->seq;
        printf("R %d %d %d %d %d %d %d\n", i, rank, e->cH, e->cV, e->added, e->hurt, e->dontSet);
    }
}
#define entDump(s) fmdb_ent_dump(s)

static void fmdb_send_events_counting(St *s, int *most) {
    while (s->nev[s->evCur] > 0) {   /* sendQueuedBlockEvents, with a count after every event */
        int i = s->evCur; s->evCur ^= 1;
        for (int k = 0; k < s->nev[i]; k++) {
            BEv e = s->ev[i][k];
            BS st = get(s, e.pos);
            int before = s->ntes;
            if (TY(st) == e.blk) eventReceived(s, e.pos, st, e.id, e.param);
            int moved = 0;
            for (int j = before; j < s->ntes; j++) moved += s->tes[j].kind == TE_PISTON && !s->tes[j].source;
            if (moved > *most) *most = moved;
        }
        s->nev[i] = 0;
    }
}
static void fmdb_server_tick(St *s) {
    int most = 0;
    s->depth = 0;
    s->totalTime++;
    tickUpdates(s);
    fmdb_send_events_counting(s, &most);
    entityPhase(s);
    tileEntityPhase(s);
    if (most > 0) printf("P %d\n", most);
}
#define serverTick(s) fmdb_server_tick(s)
#include "drv_cases.c"
