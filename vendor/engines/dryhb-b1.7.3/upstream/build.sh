#!/bin/sh
# Build the MCB1.7.3 / Core_rails (Minecraft Beta 1.7.3) C engine: engine/bengine.h (block engine), engine/bent.h (minecart entities),
# drv_cases.c (test-case driver printing the same canonical trace as oracle/WSim.java). Output (git-ignored): umcases.
set -e
cd "$(dirname "$0")"
gcc -O2 -march=native -ffp-contract=off -Wall -Wextra -Wno-unused-function -DBX=96 -DBY=96 -DBZ=96 -o umcases drv_cases.c -lm
echo built umcases
