# Constructing a flying machine with displacement along all three axes

## Goal

Build a flying machine in vanilla Minecraft Java Edition whose net displacement in one repeating cycle has nonzero components along all three axes.

## Statement

Let `(dx, dy, dz)` be the displacement of the entire machine over one cycle. All three components must be nonzero in the same movement mode. For example, a machine that advances one block east, one block up and one block south per cycle would have displacement `(1, 1, 1)`.

The [piston push limit](../2/README.md) is 12 blocks. Each piston must stay within this limit on every push or pull during startup and flight.

## Known construction

[ilmango's diagonal flying machine](https://youtu.be/TQjxJRm_GHM) uses a push limit of 19. Can a machine repeat a three-axis displacement with the vanilla limit of 12?
