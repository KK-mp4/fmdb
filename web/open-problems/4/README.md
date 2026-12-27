# Determining the maximum number of distinct movement modes of a flying machine

## Statement

In Minecraft Java Edition, consider a fixed finite flying machine in a fixed orientation. A movement mode is a self-sustaining periodic motion obtainable by an initial activation of that machine. After startup, the machine's complete operating state must repeat after a nonzero translation.

Following the archive's convention, represent a mode by `(x, y, z, T)`, where `(x, y, z)` is the displacement in blocks over one cycle and `T` is the cycle length in game ticks. Use the smallest positive cycle length for which the complete state repeats up to translation. Two modes are distinct if their displacement vectors or cycle lengths differ. Different starting phases or repeated traversals of the same cycle count only once.

All modes must be obtainable from the same initial build without adding, removing, or reorienting its components. Rotating or reflecting the entire build does not add modes. A construction should specify its game version and how each mode is activated.

## Goal

Determine whether there is a universal finite upper bound on the number of distinct movement modes of a flying machine, with no limit on machine size. If such a bound exists, find the smallest bound and construct a machine attaining it. Otherwise, construct a family of machines with arbitrarily many distinct movement modes.

## Known examples

Movement modes can differ even when the direction of travel is the same. [Machine #409](/?id=409) moves 1 block in the same horizontal direction in either 13 or 15 game ticks, giving it 2 movement modes.

![Machine #409, with one direction of travel and two movement modes of 13 and 15 gt/cycle](assets/1.webp)

Using the same idea KK made a bidirectional flying machine with four movement modes: [Machine #1646](/?id=1646).

![Machine #1646, with two directions of travel and four movement modes of 13 and 15 gt/cycle](assets/2.webp)

A quadridirectional flying machine can have 4 movement modes, one for each direction. For example, [machine #1298](/?id=1298) has modes `(-1, 0, 0, 10)`, `(1, 0, 0, 10)`, `(0, 0, -1, 10)`, and `(0, 0, 1, 10)`.

[FM-1965](/?id=1965) by DicoTheRedstoner and Sidney600MC has 16 modes in a single direction. It moves one block per cycle with periods from 57 to 84 game ticks in steps of 3, then 90, 96, 102, 105, 108 and 114 ticks. This gives a lower bound of 16 on the maximum number of modes.
