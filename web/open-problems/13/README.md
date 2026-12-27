# Constructing all rational flying machine speeds

## Statement

We define a flying machine as a non-empty (contains at least one block) set of blocks that has at least one displacement vector v in Z^3 different from 0 and a period T > 0 such that, when the 'flying machine' is activated, it translates by v in T game ticks.

For a valid flying machine, we define its speed (in blocks per game tick) as `|v|_1/T` with `|v|_1` the [taxicab norm](https://en.wikipedia.org/wiki/Taxicab_geometry) of the displacement vector.
The speed in blocks per second is `20 × |v|_1/T`.

## Goal

For each positive rational speed up to the current upper bound in [problem #1](../1/README.md), construct a horizontal unidirectional engine that reaches that speed.

The goal assumes an unlimited world (see [In-game limits](#in-game-limits)).


## How to start

For engines that move one block per cycle, the speed is `20/T`. A starting point is to combine three common piston extension delays into a period `T = 3a + 4b + 6c` for nonnegative integers `a`, `b` and `c`.

 * 3 gt by pushing a normal piston into a position where it is powered by a redstone block
 * 4 gt by pushing any piston alongside an observer
 * 6 gt by pushing a sticky piston alongside an observer that will retract 6gt later

These delays sum to every positive integer except 1, 2 and 5. A working engine also has to move its own components within the piston push limit. For instance, the 3-tick sum would give 20/3 blocks per second, above the proven bound for classic horizontal engines.

For faster speeds, a machine can travel several blocks per cycle. [FM-987](/?id=987) moves 3 blocks in 12 ticks for 5 blocks per second. [FM-404](/?id=404) moves 2 blocks in 10 ticks for 4 blocks per second. [FM-1510](/?id=1510) moves 1 block in 6 ticks for 10/3 blocks per second.

To get slower speeds, bounce a bidirectional engine between two moving stations. If the stations are `d` blocks apart and the engine takes `Q` ticks per block, a round trip takes `T = 2dQ + R₁ + R₂` ticks, where `R₁` and `R₂` are the delays for reversing direction. If each station advances one block per round trip, the overall speed is `20/T` blocks per second.

For a reversible lamp engine with `Q = 10`, this gives `T = 20d + R₁ + R₂`. As the separation grows, the speed approaches `1/d` blocks per second.

Another approach is to advance one block whenever two engines with periods `P₁` and `P₂` return to their starting phases together. For coprime periods, this happens every `P₁ × P₂` ticks. This can produce a long period from two short ones.

## Timing result

The timing model gives a pair of integers for every speed in its range. Constructing a machine for each speed remains open.

Assume a minimum of 3 game ticks per block of net displacement, so that 3|v|_1 ≤ T. **The speeds allowed by this timing are exactly the rational numbers x with 0 < x ≤ 20/3 blocks per second.** The value 20/3 is only the timing limit: the proven upper bounds on real engines are lower.

### Proof of rationality for simple engines
For any engine with a displacement vector v and a period T, the speed is `20 × |v|_1/T` blocks per second, which is always a rational number as `|v|_1` and `T` are integers.
Any strict flying machine according to the [Statement](#statement) has a rational speed.

Conversely, for any rational a/b in the interval, with positive integers a and b, choose `|v|_1 = a` and `T = 20b`. This gives `20 × |v|_1/T = a/b`, and `a/b ≤ 20/3` gives `3|v|_1 ≤ T`.

### In-game limits

Within Minecraft's [world border](https://minecraft.wiki/w/World_border) and [build-height limits](https://minecraft.wiki/w/Altitude), the net displacement |v|_1 is bounded. Above any given speed greater than 0, the period T is then bounded too, so only finitely many distinct speeds can be realized there.

### Enumerating distinct speeds

Two timing pairs give the same speed exactly when their ratios |v|_1/T agree. Reducing each ratio gives a unique pair with gcd(|v|_1, T) = 1. Reduction preserves the timing inequality, so keeping only coprime pairs gives every speed once. For example, 2 blocks in 6 ticks gives the same speed as 1 block in 3 ticks. The reduced pair describes the shortest integer timing for that speed, while a machine may have a longer repeating cycle.

Cap the displacement to make a finite plot. The following generator visits the displacements in increasing order and visits the ticks in increasing order within each displacement. It also stops at 40 ticks per block (0.5 bps) to keep the list finite.

```python
from fractions import Fraction
from math import gcd

def speeds(max_blocks):
    for blocks in range(1, max_blocks + 1):
        for ticks in range(3 * blocks, 40 * blocks + 1):
            if gcd(blocks, ticks) == 1:
                yield Fraction(20 * blocks, ticks)
```

### Speed sequence

[![Scatter plot of 445 distinct speeds grouped by displacement from 1 to 6 blocks per cycle. Each group descends as cycle length increases. A dashed line marks 5 blocks per second.](assets/1.webp)](assets/1.webp)

The first group runs from `20/3` to `1/2` blocks per second. The two-block group starts at `40/7` because the six-tick pair is already represented. The dashed line marks the 5 blocks per second catalog record at the time of writing. [Machine #987](https://flying-machine-db.vercel.app/?id=987) moves 3 blocks in 12 game ticks per cycle.

## Historical notes

- Mythical Pingu and ZooM Strike built the first 5 blocks per second flying machine. [Original demonstration](https://youtu.be/3Nmy8B9IO-k)
- hacker mann first discussed the theoretical maximum of `20/3` blocks per second. The design requires an unlimited piston push limit. Mythical Pingu later compacted the design. [hacker mann's video](https://youtu.be/FkitvfBbBxw) · [Mythical Pingu's compact design](https://discord.com/channels/770358260905148416/808761783677616219/818588145104584715)

## Relaxed definition

A relaxed flying machine sits between the strict and the loose definitions:
 * as in the strict definition, all blocks of the configuration must move
 * unlike in the strict definition, the displacement vector v and the period T depend on time, so they can change as the machine runs

The gaps between parts of the machine may grow, but all blocks must remain in the machine: no stationary blocks or static helpers are allowed.

This allows us to describe nonlinear engines. For example, if the back station moves 1 block forward and the front station moves 2 blocks forward, the gap between them grows. It is kind of like a flying machine, though not really one.

There are other examples of nonlinear machines with a finite set of blocks that still translates, such as machines carrying something like a counter.

### Can speeds be irrational?

The [Phi line](https://conwaylife.com/wiki/Phi_line) is a pair of patterns in Conway's Game of Life, built by Brett Berger in 2022. One emits gliders in a line whose slope is φ (the golden ratio), and the other produces a glider stream of density 1/φ. Neither is a strict flying machine, but they hint that even on a grid with finite steps, we can get algebraic numbers. Whether all of them are possible is not yet known. Some hints suggest that maybe they are, for a looser notion of flying machine.

## Looser definition

A loose flying machine is a flying machine (strict definition) that requires a block configuration outside of the flying machine to work as intended.

An easy example is a bouncer between a fixed wall at the origin and a station that moves one block forward per back and forth of the bouncer. This makes a simple quadratic engine, where the position of the moving station grows as ~ √t with t the time elapsed.
