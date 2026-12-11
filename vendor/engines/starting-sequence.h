/* Shared finite startup scheduler storage. Included after either Dryhb engine header. */
typedef struct { unsigned tick; int kind; P3 p; } FmdbSequenceEvent;
static FmdbSequenceEvent fmdb_sequence[512];
static int fmdb_sequence_count;
static int fmdb_sequence_next;
static struct { Pos p; int count; } fmdb_power[256];
static int fmdb_power_count;

static int fmdb_sequence_power(Pos p) {
    for (int i = 0; i < fmdb_power_count; i++)
        if (fmdb_power[i].p == p) return fmdb_power[i].count > 0;
    return 0;
}
static void fmdb_sequence_set_power(Pos p, int kind) {
    int i = 0;
    for (; i < fmdb_power_count; i++) if (fmdb_power[i].p == p) break;
    if (i == fmdb_power_count) { fmdb_power[i].p = p; fmdb_power[i].count = 0; fmdb_power_count++; }
    fmdb_power[i].count += kind == 1 ? 1 : -1;
}
static int fmdb_sequence_parse(const char *line) {
    if (fmdb_sequence_count >= 512) return 0;
    FmdbSequenceEvent *e = &fmdb_sequence[fmdb_sequence_count];
    if (sscanf(line, "fmdb_start %u %d %d %d %d", &e->tick, &e->kind, &e->p.x, &e->p.y, &e->p.z) != 5) return 0;
    fmdb_sequence_count++;
    return 1;
}
