/* fmdb platform shims, included by adapters only. Never edit upstream sources for portability. */
#ifndef FMDB_ENGINE_COMPAT_H
#define FMDB_ENGINE_COMPAT_H
#if defined(_WIN32) && defined(_MSC_VER)
#define _USE_MATH_DEFINES
#include <string.h>
#include <time.h>
#define strtok_r strtok_s
#define strdup _strdup
/* Used only by the upstream driver's benchmark timer, not simulation time. */
#define CLOCK_MONOTONIC 0
#define clock_gettime(clock_id, ts) (timespec_get((ts), TIME_UTC) == TIME_UTC ? 0 : -1)
#endif
#endif
