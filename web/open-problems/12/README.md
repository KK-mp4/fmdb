# Determining the slowest flying machines in an n × n × n cube

## Statement

A community challenge asked for the slowest flying machine that fits inside a 4 × 4 × 4 cube. This suggests a function inspired by the busy beaver: how much can a small machine delay its own progress while still continuing to fly?

For this problem, consider deterministic flying machines whose size remains bounded throughout their operation. Fix a Minecraft Java Edition version and a precise set of allowed mechanics, denoted by `R`. Results for different versions or models should be recorded separately.

An admissible operating mode must satisfy the following conditions:

- At every phase of its movement, all of the machine's blocks, piston heads, moving blocks, and any participating entities fit inside an axis-aligned `n × n × n` cube. The cube may translate with the machine. Fitting only the initial build inside the cube is insufficient.
- After a finite startup, the complete operating state repeats after a nonzero translation. The machine continues through these cycles without repeated player intervention or externally supplied activation signals.
- Motion is deterministic. Waiting for random ticks, lightning, random mob behaviour, or another chance event does not qualify.
- Auxiliary mechanisms used during the cycle count towards the size limit. The machine cannot use a growing trail, a remote timer, or a trip to a world border as extra working space.

Specify the allowed block and entity types, entity-count limits, initial data, and environmental or clock settings as part of `R`. A spatial limit alone does not bound the number of entities or the amount of configured state that could be packed into a cube. These resources must be accounted for when claiming an upper bound.

## The function

For an admissible mode, let `T` be its smallest positive cycle length in game ticks and `(dx, dy, dz)` its net displacement over that cycle. Following the archive's speed convention, define:

```text
D = |dx| + |dy| + |dz| > 0
delay = T / D                         game ticks per block

f_R(n) = sup { delay of an admissible mode fitting in an n × n × n cube }
```

Write `f(n)` when the version and rules are understood. Larger values mean slower sustained progress; a mode with delay `q` has speed `20 / q` blocks per second.

Leave `f(n)` undefined if no admissible flying machine exists at that size. If qualifying delays are unbounded, set `f(n) = ∞`. When the supremum is finite, determining whether a machine attains it is part of the problem. Optimize over operating modes as well as builds, and explain how the selected mode is activated.

A long one-time startup delay does not increase `f(n)`. Nor does a permanently stalled machine qualify: the repeating cycle must have nonzero net displacement.

## Goal

Determine the slowest deterministic flying machines that remain inside a moving n × n × n cube, starting with f(2) and f(3), and prove whether their delays are optimal or unbounded.

For each size, establish whether an admissible machine exists. A construction gives a lower bound on `f(n)`; an exact finite value also requires an upper bound covering every admissible build and mode under the same rules.

Also investigate the boundary cases: is `f(1)` undefined because no qualifying machine exists, and which entries from the 4 × 4 × 4 challenge establish bounds on `f(4)` under these stricter rules? The nonexistence of a size-1 machine is a conjecture here, rather than an assumed result.

## Results of the 4 × 4 × 4 challenge

The original results are preserved in the [4 × 4 × 4 challenge spreadsheet](assets/1.xlsx). It separates deterministic linear, deterministic nonlinear, random linear, and random nonlinear designs. Its travel-time formulas use distance as their variable; that variable is distinct from the cube side length `n` used above.

Selected entries from its **Deterministic Linear** sheet are reproduced below. The times are recorded challenge results, not certified values of `f(4)` under this problem's rules.

| Designer | Mechanism recorded in the spreadsheet | Recorded delay, gt/block |
| --- | --- | ---: |
| KK | BUD | 16 |
| KK | Bouncing sand | 55 |
| Dryhb | Slow extensions 2 | 68 |
| onetickpulse | Chest minecart timer | 463,856,467,536 |
| Myren | World timer overflow | `lcm(2^64, 3)` |
| Skye | Two falling blocks with combined periods | `lcm(2^32, 2^32 - 1) × 16` |

Each candidate needs to be checked for its full motion envelope, repeatability, state assumptions, and supported game version before it can supply a bound on `f(4)`. Other challenge entries use mechanisms excluded here, including growing counters, distant excursions, random events, and one-time stationary delays. The spreadsheet therefore provides constructions and research leads, rather than a proof that a slowest size-4 machine has been found.

## Busy beaver connection

The analogy is the search for an extremal behaviour among machines with a small description or size budget. It does not by itself establish busy-beaver growth or uncomputability for `f`.

In particular, if a chosen deterministic model has only finitely many complete states up to translation for each `n`, and its transitions can be computed, exhaustive state analysis is possible in principle. Establishing an appropriate state model, useful upper bounds, and practical ways to search it are part of the challenge.
