# Existence of a slime-block-free bidirectional vertical flying machine in Minecraft 1.11

## Statement

In vanilla Minecraft Java Edition 1.11, consider a flying machine that contains no slime blocks and can travel both vertically upwards and vertically downwards.

Both directions must be obtainable from the same build without adding, removing, or reorienting its components. An activation may select or reverse the direction, but movement in either direction must then continue through repeatable cycles.

## Goal

Construct a slime-block-free bidirectional vertical flying machine in Minecraft Java Edition 1.11.

Specify the exact game version and demonstrate sustained motion in both directions. Explain how the machine is started, stopped, and reversed, and document any required entities, environmental conditions, or special initialization. A construction that relies on mechanics introduced after 1.11 does not settle this version-specific goal.

## Solution

On 25 December 2026, MythicalPingu and Claude Opus 5.6 produced [FM-1967](/?id=1967), a 69-block machine with no slime blocks. It climbs one block every 29 game ticks and descends one block every 20 game ticks. Both directions use the same build.

The archive lists Java Edition 1.11 as the earliest assumed version. The tests ran in simulations of 1.12.2, 1.15.2 and 26.3. Direct verification in 1.11 remains open.

### How to start the machine

Use the [original schematic](/files/1967/original.schematic). Coordinates are relative to the minimum occupied corner. Choose one direction and apply power for the indicated number of game ticks.

| Direction | Start tick | Position (x, y, z) | Duration (gt) |
| --- | ---: | --- | ---: |
| Up | 0 | `(1, 0, 1)` | 2 |
| Down | 0 | `(0, 16, 1)` | 40 |
| Down | 20 | `(1, 18, 2)` | 20 |
| Down | 60 | `(1, 19, 0)` | 20 |

Opus's search notes describe four actions for descent. The saved FM-1967 schematic uses the three downward pulses above and a single pulse for ascent.

### How the design was found

Claude Opus 5.6 worked for just under an hour in Extra mode using the Flying Machine DB's [simulators](/?page=engines), catalog and analyzer. With 69 blocks, an exhaustive search of whole machines was impractical. Opus designed the layout first, then used the simulator to search for parts that needed precise timing.

1. **Trace existing machines.** Opus followed the movements of several unidirectional engines, including [FM-863](/?id=863). The 1.12.2 simulator could run hundreds to thousands of short tests per second. [Dryhb's validation report](https://github.com/Dryhb/Lean-MineCraft-Model/blob/24e7434d390fef74a0c134ad2ca266346b29e8f8/ai/engines/MC1.12/Core_tnt/c/README.md) describes tick-by-tick comparisons against the vanilla server.
2. **Choose a layout.** Four columns surround a central stack of sticky pistons. The stack stores the direction through its position. When the top pistons fire, they push the machine down. Otherwise, the engine below carries it up.
3. **Time the columns.** Opus recorded the pulses from several thousand chains of observers, lamps and pistons. It selected chains that fired at the required ticks after each move in both directions.
4. **Find an engine.** Opus tested over a million stacks for steady upward movement. About 1,200 could climb. The engine also had to stay passive when pushed down at different speeds. Opus took the three best candidates forward.
5. **Combine the parts.** Opus tried the three engines with six column designs and varied the starting gaps. The first combination to fly steadily in both directions became FM-1967.
6. **Find the starting pulses.** A single pulse started the climb. Opus searched for a sequence of pulses that would start the descent, then simplified it.

### Checks and limits

Opus reports stopping and restarting the machine at every tick of its cycle, then running 60 randomized sessions totaling 420 up and down trips without a failure. The database analyzer also found both movement modes in Dryhb's 1.12.2, 1.15.2 and 26.3 engines. The search ended with the first working design, so a smaller or simpler machine may exist.

The same designers later built [FM-2006](/?id=2006), a related 64-block horizontal machine that travels one block every 25 game ticks in either direction.

## Background

KK, Pingu, and Euler briefly explored this idea while working on a downward engine, then set it aside without completing a bidirectional design.

The related constructions below show the history of bidirectional piston technology. Some require manual activation or stationary infrastructure, so they should be read as related work rather than solutions to the vertical flying-machine problem.

## Related constructions

### Beta 1.5 with the Piston mod

- [Lumpa's piston worm](https://youtu.be/Qr-7V61d74E?list=PLI-RNUGw-AeQGG9HVwdmXcUUKKGYzKE1H), published on 27 May 2011. This uses modded pistons and predates vanilla Beta 1.7 piston technology.

### Vanilla Beta 1.7

- [Bidirectional manually activated piston worm by thegoodplays](https://youtu.be/s5_-rjXFHhw), published on 16 July 2011.
- [Movable bidirectional manually activated piston worm by Myst 777](https://youtu.be/GLxVsZtt5Zk), published on 14 December 2024.
- [Bidirectional infinitely extendable piston bridge by KK](https://discord.com/channels/1272115372312629248/1272124308994527312/1273408001780355072), posted on 15 August 2024.

### Java Edition 1.5

- [Bidirectional infinitely extendable piston bridge by Mxi and Jan](https://discord.com/channels/1272115372312629248/1272123147000479834/1272701144879337494).

### Later slime-block-free engines

- [Bidirectional horizontal engine by Modiseus](https://youtu.be/Q1HtI5X4jic), published on 17 March 2021 and demonstrated in Java Edition 1.16.5. It is a horizontal example in a later version, rather than a vertical construction verified in 1.11.

For the history of slime-block-based bidirectional designs, see [this playlist of related achievements](https://www.youtube.com/playlist?list=PLI-RNUGw-AeSxOwL4TRiyDrn2k4J8W6iA).
