# Constructing a flying machine that only works at the edge of the world

## Statement

We define a flying machine as a non-empty (contains at least one block) set of blocks that has at least one displacement vector v in Z^3 different from 0 and a period T > 0 such that, when the 'flying machine' is activated, it translates by v in T game ticks.

**An edge flying machine is a flying machine that only works at an edge of the world: at the minimum or maximum height, or along the world border.**

## Goal

Construct an edge flying machine, in two versions:
 * **Strict version:** the machine cannot create any blocks, so all of its blocks have to move.
 * **Block-creating version:** the machine can create blocks, such as frosted ice.

All directions are allowed: horizontal, including horizontal diagonals, vertical, and diagonal going up.
