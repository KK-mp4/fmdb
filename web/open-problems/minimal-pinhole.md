# What is the minimum pinhole size of a flying machine in each direction?

## Statement

In Minecraft Java Edition, consider unidirectional flying machines travelling vertically upwards, vertically downwards, or horizontally along a coordinate axis.

Following the archive's convention, define a machine's pinhole size as the number of distinct block cells in its footprint when viewed along its direction of travel. Count the space in front of each piston for its extension, and the four neighbouring cells around each slime block in the projected plane for clearance. Overlapping projected cells count only once. The opening need not be rectangular.

This problem covers all Java Edition versions. A construction should specify its version and any required entities, environmental conditions, or special initialization.

## Goal

Determine the minimum pinhole size for each direction of travel. In particular, construct a horizontal or downward flying machine with a pinhole size of 1 or 2, or prove that no such machine exists.

A nonempty flying machine has a pinhole size of at least 1, so the upward record already attains the smallest possible value. The open cases are horizontal and downward flight.

## Known bounds

The current records give upper bounds on the minimum pinhole size. For horizontal and downward flight, the lower bound of 1 leaves a gap to the known constructions of size 3.

| Direction | Lower bound | Best known construction | Designers | Date | Source |
| --- | ---: | ---: | --- | --- | --- |
| Upwards | 1 | 1 | Eddxample | 29 October 2017 | [Video](https://youtu.be/EU_4QeRMyUQ) |
| Downwards | 1 | 3 | KK and Pingu | 19 September 2021 | [Video](https://youtu.be/6lySlmnePDI) |
| Horizontal | 1 | 3 | Euler | 18 June 2023 | [Video](https://youtu.be/JMhO5sycFTM) |

### Upwards: pinhole size 1

![Upward flying machine with pinhole size 1, by Eddxample](images/pinhole%20upwards.webp)

### Horizontal: pinhole size 3

![Horizontal flying machine with pinhole size 3, by Euler](images/pinhole%203%20horizontal.webp)

### Downwards: pinhole size 3

![Downward flying machine with pinhole size 3, by KK and Pingu](images/pinhole%20downwards.webp)
