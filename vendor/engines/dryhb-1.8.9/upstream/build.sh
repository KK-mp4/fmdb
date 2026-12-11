#!/bin/sh
# Build the MC1.8 / Core_tnt (1.8.9) C engine: engine/umengine.h (1.8.9 block engine), engine/ument.h (entities), drv_cases.c
# (test-case driver printing the same canonical trace as oracle/WSim.java). Output (git-ignored): umcases.
set -e
cd "$(dirname "$0")"
gcc -O2 -march=native -ffp-contract=off -Wall -Wextra -Wno-unused-function -DBX=96 -DBY=96 -DBZ=96 -o umcases drv_cases.c -lm
echo built umcases
