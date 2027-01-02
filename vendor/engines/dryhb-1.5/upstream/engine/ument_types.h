/* ument_types.h: entity records and St fields of MC1.5/Core_tnt (see ument.h). */
#ifndef MAXENT
#define MAXENT 256
#endif
#define MC_SLOTS 27
enum { E_NONE, E_FALLING, E_TNT, E_CART, E_CHEST, E_HOPPER, E_FURNACE };
typedef struct { double lo[3], hi[3]; } AABB;
/* Entity fields that matter [Entity] + subclasses. Kept in World.loadedEntityList order (array order). */
typedef struct {
  uint8_t type, dead, onGround, cH, cV, added, inReverse, hurt, enabled, dontSet;
  float width, height, fallDistance, yaw, prevYaw;
  double p[3], prev[3], m[3];
  AABB bb; int32_t cc[3]; int64_t seq;          /* chunkCoordX / Y (section) / Z and order inside that chunk section list */
  BS tile; int32_t fallTime, fuse, fuel, ticker, ticks; double pushX, pushZ;
  uint8_t ik[MC_SLOTS], ic[MC_SLOTS];             /* container slots: item kind (0 = empty), count */
} Ent;
#define ENT_STATE_FIELDS Ent ents[MAXENT]; int nent; int64_t entSeq; int slabTop;  /* shared bounds of the wooden slab Block */
