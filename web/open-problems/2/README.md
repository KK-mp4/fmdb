# Establishing a lower bound on the piston push limit required for self-propulsion

## Statement

We define a flying machine as a non-empty (contains at least one block) set of blocks that translates by a non-zero displacement vector in non-zero finite time.

Engine types are types of flying machine with a set of hypotheses.
For example, we can define the 'classic' type as flying machines which are able to use all available blocks in their version, that operate deterministically and don't use 0-ticking.
Another example is the 'slimeless' type where they can use all the available blocks in the version except slime (and honey), operating deterministically and don't use 0-ticking.

Due to the anisotropy of redstone, we can consider different directions of flying machine, including horizontal straight (north, east, south, west), horizontal diagonals, vertical (up, down), and other non-cardinal directions v.

**The minimal push limit of a given flying machine is the maximum number of blocks moved by a single piston push or pull during startup or a repeating cycle.**

For example, if a piston needs to push 5 blocks during the cycle and the other piston only 3 blocks, then the minimal push limit is 5.

## Goal

Improve the bounds on the minimal push limit.

For all engine types and directions:
 * construct a flying machine with a lower minimal push limit than the record
 * prove a bound on the minimal push limit (may be 1)


## How to start

A good way to start is to look at the current status at the [Minimal push limit spreadsheet](https://docs.google.com/spreadsheets/d/10UVm833lFvP1hIcdjBCHAlcrNGAyYjM5KzwMctDExKI/edit?usp=sharing).

## Examples of upper bounds

The usual 10 gt engine works in all six cardinal directions with a push limit of 3. The archive includes [horizontal](/?id=1738), [upward](/?id=1739) and [downward](/?id=1744) examples.

[KK](/designers?id=311) and [DividedByZero](/designers?id=104) built a [unidirectional horizontal engine with a minimal push limit of 2](/?id=1163).

[Matthew Bolan](https://flying-machine-db.vercel.app/designers?id=319) and [dutchen](https://flying-machine-db.vercel.app/designers?id=320) managed to create a 'universal' [engine](https://flying-machine-db.vercel.app/?id=1161) that requires only push limit 1.
It is composed roughly of two symmetric parts A and B.
It boards a computer with a program that allows it to move blocks of the other part one by one. Part A moves part B's blocks forward, then deactivates as part B activates and moves forward A's blocks, completing the cycle.
The machine can be loaded with a different program that would allow movement for any displacement vector (smaller than the part's half size?).
This construction attains the lower bound of 1 for the unrestricted problem. A machine that moves blocks by piston action must move at least one block per successful push or pull.

For other restrictions that invalidate the PL1 engine (without observers, transparent, ...), the lower bound is not 1, and is thus potentially improvable.

