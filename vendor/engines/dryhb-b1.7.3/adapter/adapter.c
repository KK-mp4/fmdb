/* mcb173_core_rails.c: fmdb's build of the MCB1.7.3/Core_rails test driver (vendor/engines/dryhb-b1.7.3/upstream/drv_cases.c).
   fmdb code; the upstream files are preserved (build.rs patches private copies).

   It behaves like the engine's `umcases start.txt trigger.txt maxTicks` and prints the same trace, plus after a tick's lines:

       P <n>      the most blocks one piston move carried since the previous dump
       R ...      entity state the trace omits but the next tick reads

   Beta 1.7.3 has no block-event queue: a piston moves inside the neighbour update that powers it, so the count is taken in the
   engine's extend and retract code (starting-sequence.patch). The same patch adds the external startup power.
   `#fmdb_start` trigger lines are startup events; `#fmdb_entity <onground> <fall distance>` start lines restore, in entity
   order, the saved state the driver does not parse. Compiled by build.rs with -DBX/-DBY/-DBZ=192 and -ffp-contract=off. */
#include "../../compat.h"
#include <stdint.h>
typedef struct { int32_t x, y, z; } P3;
typedef int64_t Pos;
#include "engine/bengine.h"
#include "../../starting-sequence.h"

static Pos fmdb_pos(int x, int y, int z) {
    return (Pos)(((uint64_t)(x & 0x1fffff) << 42) | ((uint64_t)(y & 0x1fffff) << 21) | (uint64_t)(z & 0x1fffff));
}
static int fmdb_power_at(int x, int y, int z) { return fmdb_sequence_power(fmdb_pos(x, y, z)); }

/* A power change reaches the block at `p` and its neighbours, as a lever switched there would. */
static void fmdb_apply_power(St *s, P3 p, int kind) {
    fmdb_sequence_set_power(fmdb_pos(p.x, p.y, p.z), kind);
    int id = getId(s, p.x, p.y, p.z);
    if (id > 0) blockOnNeighborChange(s, id, p.x, p.y, p.z, B_LEVER);
    notifyNeighbors(s, p.x, p.y, p.z, B_LEVER);
}

static void fmdb_client_tick(St *s) {
    while (fmdb_sequence_next < fmdb_sequence_count && fmdb_sequence[fmdb_sequence_next].tick == (unsigned)s->time) {
        FmdbSequenceEvent *e = &fmdb_sequence[fmdb_sequence_next++];
        s->depth = 0;
        if (e->kind == 0) {
            int id = getId(s, e->p.x, e->p.y, e->p.z);
            if (id > 0) blockOnNeighborChange(s, id, e->p.x, e->p.y, e->p.z, 0);
        } else {
            fmdb_apply_power(s, e->p, e->kind == 3 ? 1 : e->kind);
            if (e->kind == 3) fmdb_apply_power(s, e->p, 2);
        }
    }
    clientTick(s);
}
#define clientTick(s) fmdb_client_tick(s)

static struct { int onGround; float fallDistance; } fmdb_saved[MAXENT];
static int fmdb_saved_count;

static void fmdb_ent_init(St *s) {
    entInit(s);
    for (int i = 0; i < s->nent && i < fmdb_saved_count; i++) {
        s->ents[i].onGround = (uint8_t)fmdb_saved[i].onGround;
        s->ents[i].fallDistance = fmdb_saved[i].fallDistance;
    }
}
#define entInit(s) fmdb_ent_init(s)

static void fmdb_dump_runtime_state(St *s) {
    entDump(s);
    for (int i = 0; i < s->nent; i++) {
        const Ent *e = &s->ents[i];
        int rank = 0;
        for (int j = 0; j < s->nent; j++) rank += s->ents[j].seq < e->seq;
        /* prevPosX/Z enter the b1.7.3 cart collision; only a pushing furnace cart draws from its Random. */
        char dx[24], dz[24];
        hexd(e->prev[0] - e->p[0], dx);
        hexd(e->prev[2] - e->p[2], dz);
        long long rnd = e->type == 2 && (e->pushX != 0.0 || e->pushZ != 0.0) ? (long long)e->rnd : 0;
        printf("R %d %d %d %d %s %s %lld\n", i, rank, e->colH, e->added, dx, dz, rnd);
    }
    if (fmdb_most > 0) printf("P %d\n", fmdb_most);
    fmdb_most = 0;
}
#define entDump(s) fmdb_dump_runtime_state(s)

#define main fmdb_driver_main
#include "drv_cases.c"
#undef main

int main(int argc, char **argv) {
    fmdb_sequence_count = fmdb_sequence_next = fmdb_power_count = fmdb_saved_count = fmdb_most = 0;
    if (argc == 4) {
        char line[8192];
        FILE *fp = fopen(argv[1], "r");
        if (!fp) return 2;
        while (fgets(line, sizeof line, fp))
            if (!strncmp(line, "#fmdb_entity ", 13) && fmdb_saved_count < MAXENT &&
                sscanf(line + 13, "%d %f", &fmdb_saved[fmdb_saved_count].onGround, &fmdb_saved[fmdb_saved_count].fallDistance) == 2)
                fmdb_saved_count++;
        fclose(fp);
        fp = fopen(argv[2], "r");
        if (!fp) return 2;
        while (fgets(line, sizeof line, fp)) {
            if (!strncmp(line, "#fmdb_start ", 12) && !fmdb_sequence_parse(line + 1)) { fclose(fp); return 2; }
        }
        fclose(fp);
    }
    return fmdb_driver_main(argc, argv);
}
