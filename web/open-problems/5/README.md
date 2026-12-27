# Determining the minimum traversable aperture dimensions for each direction of flight

## Statement

In Minecraft Java Edition, consider unidirectional flying machines travelling vertically upwards, vertically downwards, or horizontally along a coordinate axis.

Following the archive's convention, define a machine's pinhole size as the number of distinct block cells in its footprint when viewed along its direction of travel. Count the space in front of each piston for its extension, and the four neighbouring cells around each slime block in the projected plane for clearance. Overlapping projected cells count only once. The opening need not be rectangular.

This problem covers all Java Edition versions. A construction should specify its version and any required entities, environmental conditions, or special initialization.

## Goal

Determine the minimum pinhole size for each direction of travel. In particular, construct a horizontal or downward flying machine with a pinhole size of 1 or 2, or prove that no such machine exists.

A nonempty flying machine has a pinhole size of at least 1, so the upward record already attains the smallest possible value. The open cases are horizontal and downward flight.

## Known bounds

The current records give upper bounds on the minimum pinhole size. For horizontal and downward flight, the lower bound of 1 leaves a gap to the known constructions of size 3.

| Direction | Lower bound | Best known construction | Machine | Designers | Date | Source |
| --- | ---: | ---: | --- | --- | --- | --- |
| Upwards | 1 | 1 | [FM-453](/?id=453) | EDDxample | 29 October 2017 | [Video](https://youtu.be/EU_4QeRMyUQ) |
| Horizontal | 1 | 3 | [FM-1992](/?id=1992) | Leonhard Euler | 27 September 2023 | [Discord](https://discord.com/channels/770358260905148416/964947217658044436/1156388916111347773) |
| Downwards | 1 | 3 | [FM-863](/?id=863) | KK and MythicalPingu | 19 September 2021 | [Video](https://youtu.be/6lySlmnePDI) |

### Upwards: pinhole size 1

[![FM-453 by EDDxample, an upward flying machine with pinhole size 1](assets/1.webp)](/?id=453)

### Horizontal: pinhole size 3

[![FM-1992 by Leonhard Euler, a horizontal flying machine with pinhole size 3](assets/2.webp)](/?id=1992)

### Downwards: pinhole size 3

[![FM-863 by KK and MythicalPingu, a downward flying machine with pinhole size 3](assets/3.webp)](/?id=863)
