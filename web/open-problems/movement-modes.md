# How many distinct movement modes can a flying machine have?

## Statement

In Minecraft Java Edition, consider a fixed finite flying machine in a fixed orientation. A movement mode is a self-sustaining periodic motion obtainable by an initial activation of that machine. After startup, the machine's complete operating state must repeat after a nonzero translation.

Following the archive's convention, represent a mode by `(x, y, z, T)`, where `(x, y, z)` is the displacement in blocks over one cycle and `T` is the cycle length in game ticks. Use the smallest positive cycle length for which the complete state repeats up to translation. Two modes are distinct if their displacement vectors or cycle lengths differ. Different starting phases or repeated traversals of the same cycle count only once.

All modes must be obtainable from the same initial build without adding, removing, or reorienting its components. Rotating or reflecting the entire build does not add modes. A construction should specify its game version and how each mode is activated.

## Goal

Determine whether there is a universal finite upper bound on the number of distinct movement modes of a flying machine, with no limit on machine size. If such a bound exists, find the smallest bound and construct a machine attaining it. Otherwise, construct a family of machines with arbitrarily many distinct movement modes.

## Known examples

Movement modes can differ even when the direction of travel is the same. [Machine #409](/?id=409) moves 1 block in the same horizontal direction in either 13 or 15 game ticks, giving it 2 movement modes.

![Machine #409, with one direction of travel and two movement modes of 13 and 15 gt/cycle](images/2%20movement%20modes.webp)

A four-way flying machine can have 4 movement modes, one for each direction. For example, [machine #358](/?id=358) has modes `(-1, 0, 0, 14)`, `(1, 0, 0, 14)`, `(0, 0, -1, 14)`, and `(0, 0, 1, 14)`. Thus, the maximum number of movement modes, if finite, is at least 4.
