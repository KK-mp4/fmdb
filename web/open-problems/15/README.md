# Constructing a space-filling flying machine

## Statement

We define a flying machine as a non-empty (contains at least one block) set of blocks that moves when activated, with all of its blocks remaining in the machine. Its displacement vector v in Z^3 and period T > 0 may change over time.

We define the world W as the set of blocks within the world border, a square reaching 30 million blocks each way in X and in Z, and within the height limit. The Y range depends on the game version.

**A flying machine is space-filling if, for every block x of W, there is a time t at which the machine visits x.** Its path is then a [space-filling curve](https://en.wikipedia.org/wiki/Space-filling_curve) of W.

Such a machine would be the most universal flying machine: it eventually moves from any location to any other location.

## Goal

Construct a space-filling flying machine.

The world border may be used to make the machine bounce, and we can assume that world border detectors can be built.

## How to start

Some ideas:
 * Follow a well-known space-filling curve, such as the [Hilbert curve](https://en.wikipedia.org/wiki/Hilbert_curve).
 * Build it like a 3D printer: an XZ scan that bounces on the world border, carrying a quadridirectional flying machine that can move up and down on its own. The Y step is triggered each time the scan reaches a corner, going from corner to corner.

## How long would it take?

A first attempt will probably run at 2 blocks per second or even slower. At 2 bps, on a 60 million × 60 million block area, with Y from 0 to 256, visiting blocks one at a time:

| Distance to cover | Blocks travelled | Time at 2 bps |
|---|---|---|
| One line across the world | 6 × 10⁷ | 347 days |
| One horizontal layer | 3.6 × 10¹⁵ | 57 million years |
| All 256 layers | 9.2 × 10¹⁷ | 14.6 billion years |
| With a 5-block margin at the top and bottom (246 layers) | 8.9 × 10¹⁷ | 14.0 billion years |

For comparison, the universe is about 13.8 billion years old.

A machine that covers several blocks at once is faster: covering a 5 × 5 cross-section on each pass would bring the total down to about 580 million years. Turns and layer changes are ignored in these figures.

## What exists today

 * Machines that can cover any shape in 2D.
 * Labyrinth runners, which try every path. I think ilmango has one on YouTube (TODO: link).
 * World eaters, which work in 2D rather than 3D: they go back and forth along X and then move along Z. Some follow an obsidian outline, so they can take any shape, and then visit every block in that shape.
