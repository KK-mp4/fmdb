# Establishing a lower bound on the redstone dust cost of unidirectional horizontal flying machines

## Statement

In Minecraft Java Edition, crafting a [piston](https://minecraft.wiki/w/Piston#Crafting) requires 1 redstone dust. A sticky piston has the same redstone dust cost. Define the redstone dust cost of a flying machine as the total redstone dust required to craft its components, including their ingredients, with the cost of a recipe divided equally among its output items. For example, crafting 6 [detector rails](https://minecraft.wiki/w/Detector_Rail#Crafting) requires 1 redstone dust, so each detector rail contributes 1/6.

This problem covers all Java Edition versions. A construction should specify its version and any required entities, environmental conditions, or special initialization.

## Goal

Construct a unidirectional horizontal flying machine with a redstone dust cost of less than 13/6, or prove that no such machine exists.

## Known lower bound

The [Lean MineCraft Model](https://github.com/Dryhb/Lean-MineCraft-Model) proves that a moving flying machine needs at least 2 pistons: [`onePiston_static`](https://github.com/Dryhb/Lean-MineCraft-Model/blob/main/ai/lean/UM/Speed/OneP.lean) rules out translation when all pistons occupy a single position. The theorem applies to valid periodic machines in its Java Edition 26.3 core model, without zero-tick placements.

The separate [argument ruling out machines made only of pistons](https://github.com/Dryhb/Lean-MineCraft-Model/blob/main/ai/lean/UM/Speed/NonPiston.lean) remains conditional on the unproved hypotheses `PistonOnlyStep` and `UnpoweredStep`. It establishes the need for a non-piston block under those hypotheses, rather than an unconditional power-source theorem for all Java Edition versions.

## Known upper bound

The current horizontal record, proposed by KK and built by Pingu, uses 2 pistons and 1 detector rail, giving a redstone dust cost of 2 + 1/6 = 13/6.

![Horizontal flying machine with a redstone dust cost of 13/6, proposed by KK and built by Pingu](assets/1.webp)

## Downward constructions

On 28 January 2022, Leonhard Euler built [FM-1998](/?id=1998). It descends one block every 41 game ticks. A minecart activates its detector rail, and the two pistons and rail cost 2 + 1/6 = 13/6 redstone dust.

![FM-1998 by Leonhard Euler, a downward flying machine with two pistons and a minecart on a detector rail](assets/3.webp)

On 9 December 2026, Dryhb created a unidirectional downward flying machine with a redstone dust cost of 2. This establishes an upper bound of 2 for downward flight; the horizontal problem above remains open.

![Unidirectional downward flying machine with a redstone dust cost of 2, created by Dryhb on 9 December 2026](assets/2.webp)

## Movable power sources

The following power sources can be moved by pistons in Java Edition and can power a piston directly or through a conductive block. Each is available only in versions that include it.

| Component | Redstone dust cost | Activation |
| --- | ---: | --- |
| [Lightning rod](https://minecraft.wiki/w/Lightning_rod) (including oxidized and waxed variants where available) | 0 | Struck by lightning. |
| [Detector rail](https://minecraft.wiki/w/Detector_Rail) | 1/6 | A minecart is on the rail. The rail must remain supported after movement. |
| [Observer](https://minecraft.wiki/w/Observer) | 2 | Detects a change in front of it; moving an inactive observer also causes a pulse. |
| [Target](https://minecraft.wiki/w/Target) | 4 | Hit by a projectile. |
| [Block of redstone](https://minecraft.wiki/w/Block_of_Redstone) | 9 | Always active. |

Assuming the two-piston lower bound extends to the full scope of this problem, any improvement must use exactly 2 pistons and cannot afford even 1 detector rail. Among the sources above, only lightning rods fit the remaining budget. Such a construction would have a redstone dust cost of 2 and must explain how it maintains or renews their power during flight. Excluding lightning rods, 13/6 is optimal under the same lower-bound assumption.
