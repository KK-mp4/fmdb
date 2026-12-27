# Constructing a splitting flying machine

## Statement

We define a flying machine as a non-empty (contains at least one block) set of blocks that has at least one displacement vector v in Z^3 different from 0 and a period T > 0 such that, when the 'flying machine' is activated, it translates by v in T game ticks.

**A splitting flying machine is a machine that separates into two independent flying machines, where each part is a valid flying machine on its own.** No blocks may be left behind: every block ends up in one of the two machines.

## Goal

Construct a splitting flying machine.

Harder version: a machine that repeats the split for as long as it was loaded with parts.

## How to start

The machine needs a trigger to split: a machine that always comes back to the same state would never do it. Some ideas:
 * A flying machine carries the two parts of a basic 10 gt engine. An on-board counter triggers at some point and assembles them. The new machine could then fly off perpendicular to the main one.
 * The machine flies straight into a wall, and on impact splits into two parts, one going right and one going left.

## What exists today

 * MythicalPingu has a video using chunk duping to make a flying machine copy itself (TODO: link).
 * Mumbo Jumbo has made something like a flying machine assembly line, a bit like a creator in the Game of Life, I think (TODO: link).
