#!/bin/sh
# Build the MC1.15 / Core_tnt C engine (ported from MC26.3/Core_tnt). Layout: engine/umengine.h (the engine; every function carries a
# `/* @ref Java: ... | Lean: ... */` line, refreshed by ai/engines/tools/javarefs.py), engine/umrun.h (run/outcome layer),
# drv_*.c (problem drivers). Outputs (git-ignored):
#   umpinhole : drv_pinhole.c, pin-hole box, -O3 + PGO
#   umcases   : drv_cases.c, test-case driver, box 192^3
#   umshapes  : drv_shapes.c, 3D shape problems, box 30^3 = 16^3 world + 1 + margin 6
# Origin: copy of ai/flat/c (2026-12-06), whose umflat.c stays the locked reference build.
set -e
cd "$(dirname "$0")"
TRAIN="1 7 64 12 400 64 1 B 3 100000|1 5 16 12 400 64 1 B 4 50000|0 5 16 11 400 64 1 B 5 50000|0 6 32 11 400 64 1 B 6 30000"
P=$(mktemp -d)
gcc -O3 -march=native -ffp-contract=off -fprofile-generate -fprofile-dir="$P" -o umpinhole drv_pinhole.c -lm
echo "$TRAIN" | tr '|' '\n' | while read -r a; do ./umpinhole $a 2>/dev/null; done
gcc -O3 -march=native -ffp-contract=off -fprofile-use -fprofile-dir="$P" -fprofile-correction -Werror=missing-profile -o umpinhole drv_pinhole.c -lm
rm -rf "$P"
gcc -O3 -march=native -ffp-contract=off -DBX=192 -DBY=192 -DBZ=192 -DMAXBE='(1<<20)' -o umcases drv_cases.c -lm
gcc -O3 -march=native -ffp-contract=off -DBX=30 -DBY=30 -DBZ=30 -o umshapes drv_shapes.c -lm
echo built umpinhole umcases umshapes
