# Establishing an upper bound on flying machine speed

## Statement

We define a flying machine as a non-empty (contains at least one block) set of blocks that has at least one displacement vector v in Z^3 different from 0 and a period T > 0 such that, when the 'flying machine' is activated, it translates by v in T game ticks.

For a valid flying machine, we define its speed (in blocks per game-tick) as |v|_1/T with |v|_1 the [taxicab norm](https://en.wikipedia.org/wiki/Taxicab_geometry) of the displacement vector.
The speed s in blocks per second is 20*|v|_1/T.

Engine types are types of flying machine with a set of hypotheses.
For example, we can define the 'classic' type as flying machines which are able to use all available blocks in their version, that operate deterministically and don't use 0-ticking.
Another example is the 'slimeless' type where they can use all the available blocks in the version except slime (and honey), operating deterministically and don't use 0-ticking.

Due to the anisotropy of redstone, we can consider different directions of flying machine, including horizontal straight (north, east, south, west), horizontal diagonals, vertical (up, down), and other non-cardinal directions v.

## Goal

Improve the upper bound on flying machine speed.

This can take multiple forms:
 * For a given engine type and direction, tightening the speed upper bound to a lower speed
 * Generalizing results from one engine type to another with more/fewer hypotheses
 * Establishing bounds on previously unbounded types

Lean proofs in collaboration with the [Lean Minecraft Model](https://github.com/Dryhb/Lean-MineCraft-Model) are welcome, as well as 'natural language' proofs and ideas.

## How to start

A good way to start is to understand how this may be achieved in this Reddit comment by Myren [link](https://www.reddit.com/r/redstone/comments/n74fh3/comment/gxbe25t/?context=3) where he puts forward a proof that classic engines cannot go faster than 80/13 = 6.15384... blocks per second, using the push limit of pistons.
Other proofs are visible in the [Lean Minecraft Model](https://github.com/Dryhb/Lean-MineCraft-Model), such as using the fact that an engine requires at least one power source, hence 'eating' the push limit resource available for pistons going forward, as well as various requirements for additional 'non-piston' blocks which all contribute to a lower bound.

## Known upper bound

The [Lean Minecraft Model website](https://dryhb.github.io/Lean-MineCraft-Model/) tracks currently proven bounds in Lean, but other arguments may not be present there, or not formalized. We present here an extract of various sources.

We define the following numbers for a given flying machine:
 * C - Real blocks (pistons, slime, ... not piston heads, moving blocks ...)
 * n - Pistons (normal or sticky)
 * m - Non-pistons, m = C-n
 * r - rows: lines parallel to the travel direction d that contain a block
 * u - rows that contain a block but no piston

### Classic Horizontal straight

Using the push limit 12 restriction and a maximum of 3gt/block for piston, [Myren](https://flying-machine-db.vercel.app/designers?id=318) [proved](https://www.reddit.com/r/redstone/comments/n74fh3/comment/gxbe25t/?context=3) an upper bound of 80/13 = 6.15384... blocks per second. This result was formalized in the [Lean Minecraft Model](https://dryhb.github.io/Lean-MineCraft-Model/).

A proved upper bound is 80*(C-M) / (13C - 12M), with M = max(2, u, m). For asymptotically big machines (C -> infinity), it recovers the Myren bound, and is strictly better for finite machines.
For example, for the [5bps engine by MythicalPingu](https://flying-machine-db.vercel.app/?id=987), C=38, n=13, m=25, r=21, u=8, M=25 ==> upper bound of 5.36... blocks per second.
Another example, with a 3.33... blocks per second [ilmango engine](https://flying-machine-db.vercel.app/?id=1510) on the Pareto frontier speed-block count, C=13, n=4, m=9, r=7, u=4, M=9 ==> upper bound of 5.2456... blocks per second.


### Slimeless Horizontal Straight

The current best upper bound rests on the fact that, without slime nor honey, there is no way to move rows without having pistons for that row.
The bound is 80*(C-m)/(13C-12m+11r) blocks per second.
For the [18 gt = 1.111... bps engine](https://flying-machine-db.vercel.app/?id=1164), C=164, n=67, m=97, r=15, u=0 ==> upper bound of 4.73... blocks per second. [FM-1995](/?id=1995) by Shinji and DividedByZero reaches 2.222... blocks per second with a 9 gt cycle.

### Classic Vertical

Same bound as Classic Horizontal straight, 80*(C-M) / (13C - 12M), with M = max(2, u, m).
For the engine on the Pareto frontier, this [2.222 bps engine](https://flying-machine-db.vercel.app/?id=1350) gets a bound of 5.161... blocks per second, far from the 2.222... realization.

### With 0-ticks

Myren proved the impossibility of an 8-tuple instant extender in [this video](https://www.youtube.com/watch?v=I-MMyRzmqFI), making the maximal speed 7 blocks forward every 3gt (minimal time for blocks to arrive without 0-ticks), giving an upper bound of 7*20/3=46.666... blocks per second.

We can refine this "factually correct joke" by noticing that the blocks at the back (blocks furthest along the opposite direction of displacement) cannot be 0-ticked forward as that would require a sticky piston further back, thus that block can move at most one block forward every 3gt, giving the upper bound of 20/3=6.666... blocks per second.
This is maybe a hint that 0-ticking may not be such a strong advantage, reassuring us that upper bounds on machines that do not use 0-ticks are meaningful as an overall upper bound.

Side question: is 0-ticking an advantage for flying machine speed?
<=> Does the fastest possible flying machine include a 0-tick?
