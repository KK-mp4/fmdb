# Constructing a unidirectional spatial diagonal/oblique flying machine

## Goal

Build a flying machine in vanilla Minecraft Java Edition that moves along all three axes in each repeating cycle. One direction of travel is enough.

## Statement

Let `(dx, dy, dz)` be the net displacement of the entire machine over one cycle. All three components must be nonzero in the same movement mode. We call a machine that flies in just one such direction a **unidirectional spatial diagonal/oblique flying machine**.

- A **spatial diagonal** runs from one corner of a cube to the opposite corner. The three components have equal absolute values. For example, `(1, 1, 1)` means one block east, one block up and one block south per cycle.
- A **spatial oblique** direction also spans all three axes. The machine travels farther along at least one axis than along another. For example, `(2, 1, 1)` means two blocks east, one block up and one block south per cycle.

The [piston push limit](../2/README.md) is 12 blocks. Each piston must stay within this limit on every push or pull during startup and flight.

## Solution

On 31 December 2026, KK and GPT-6.2 Sol built [FM-2036](/?id=2036). Every 30 game ticks, the machine moves one block west, one block up and one block south. Its displacement of `(-1, 1, 1)` traces a spatial diagonal at 2 blocks per second.

The Java Edition 1.15.2 and 26.3 simulations verified this motion with a push limit of 12 throughout startup and flight.

[Download the original FM-2036 schematic](/files/2036/original.schematic)

## Known construction

[ilmango's spatial diagonal flying machine](https://youtu.be/TQjxJRm_GHM) requires a push limit of 19.

[Download ilmango's spatial diagonal flying machine (.schematic)](assets/1.schematic)

## Inspiration from the archive

### Horizontal diagonals

- [FM-1351](/?id=1351) by samnrad flies northwest. [FM-1341](/?id=1341) by samnrad and [FM-1352](/?id=1352) by ilmango and samnrad can fly northwest or southeast.
- [FM-1373](/?id=1373) by FirewolfQuasar can fly east, south or northwest. Compare its 10-tick east and south cycles with its 20-tick diagonal cycle.

### Diagonals that climb or descend

[FM-1356](/?id=1356) by ilmango and [FM-1357](/?id=1357) by Rooftop Joe each move one block horizontally and one block vertically per cycle. Both can reverse direction. Try tracing how each machine lifts its parts while advancing, then consider how to add a step along the third axis.

### Travel along one axis at a time

- [FM-1342](/?id=1342) by ilmango can fly east, west, up or down. It shares the same 14-block count and push limit of 8 as FM-1356. How does the piston sequence change when the machine combines horizontal and vertical travel in one cycle?
- [FM-1367](/?id=1367) by KK flies east, west or north. For all four horizontal directions, compare the push limits of [FM-1340](/?id=1340) by ilmango (9) and FirewolfQuasar's [FM-1959](/?id=1959) (10) and [FM-1339](/?id=1339) (12).
