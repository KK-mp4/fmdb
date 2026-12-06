#pragma once
#include <cstddef>
#include <cstdint>

extern "C" {
struct FmdbBlock { std::int32_t x, y, z; std::uint32_t state; };
struct FmdbTrial {
    std::int32_t status;
    std::uint32_t ticks, start, period;
    std::int32_t x, y, z;
    std::uint32_t minimal_push_limit;
    char error[256];
};
// status: 0 stationary, 1 verified movement, 2 budget, 3 changed shape, 4 error.
void fmdb_trial(const FmdbBlock* blocks, std::size_t count, std::int32_t tx,
                std::int32_t ty, std::int32_t tz, std::uint32_t maxTicks, bool pulse, bool measure,
                FmdbTrial* result) noexcept;
int fmdb_snapshot_selftest() noexcept;
}
