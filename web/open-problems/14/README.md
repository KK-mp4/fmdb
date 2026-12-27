# Determining the possible horizontal headings of flying machines

## Statement

Over one cycle, a flying machine has an integer displacement `(dx, dy, dz)`. Its horizontal heading is the angle of `(dx, dz)` measured from positive `x` toward positive `z`, modulo 360°. This covers horizontal travel and the horizontal component of sloped travel. A purely vertical mode has no horizontal heading.

## Goal

Characterize the headings allowed by integer displacement, find a way to enumerate them, and show how the 0°–45° sector determines the full circle.

## Solution

**In the 0°–45° sector, the possible slopes are exactly the rational numbers from 0 to 1.** An integer vector in this sector has `dx > 0` and `0 ≤ dz ≤ dx`, so its slope `dz/dx` is rational. Conversely, any reduced fraction `p/q` in `[0, 1]` gives the integer displacement `(q, p)` and heading `arctan(p/q)`.

Dividing both displacement components by their greatest common divisor leaves the heading unchanged. For example, `(4, 2)` and `(2, 1)` both have slope `1/2`, or a heading of about 26.565°. The angle comes from the arctangent of the fraction.

### Rotations and reflections

Reflect across the diagonal `dx = dz` by swapping the two components. This maps a heading `α` in 0°–45° to `90° − α` in 45°–90°. Rotate that full quadrant through 90°, 180°, and 270° to obtain the other three quadrants. Each operation preserves integer displacements.

Conversely, taking the absolute values of the two components and placing the larger one first maps any nonzero integer horizontal displacement back into the 0°–45° sector. Thus the eight sector copies account for every heading. The axes and diagonals lie on sector boundaries and are counted once each.

### The Farey sequence

The **Farey sequence of order `n`**, written `Fₙ`, lists the reduced fractions `p/q` between `0/1` and `1/1` with `q ≤ n`, in increasing order. In this sector `q` is the larger component of the reduced displacement. An order limit therefore caps that component, and applying `arctan` gives the headings in increasing angular order.

```text
F₄ = 0/1, 1/4, 1/3, 1/2, 2/3, 3/4, 1/1
```

Start with `F₁ = (0/1, 1/1)`. To advance from order `n` to `n + 1`, insert the **mediant** `(a + c)/(b + d)` between each pair of neighbors `a/b` and `c/d` whose denominators add to `n + 1`. For example, `1/3` and `1/2` are neighbors in `F₄`. Their mediant `2/5` enters in `F₅` and gives the heading of `(5, 2)` at about 21.801°.

Each interior slope gives eight headings. The slopes `0/1` and `1/1` give four axis headings and four diagonal headings, respectively. The total at order `n` is therefore `8 × (|Fₙ| − 1)`.

With no displacement cap, these headings are dense around the circle because the rational slopes are dense in the base sector and the arctangent is continuous and strictly increasing. This solves the lattice question. Realizing a heading with a flying machine requires a build that can repeat the corresponding displacement.

## Heading diagram

[![Diagram showing all 48 headings from the Farey sequence of order 4. The highlighted 0°–45° sector is expanded on an integer grid, where seven rays are labeled by their reduced slopes.](assets/1.webp)](assets/1.webp)

The seven slopes at order 4 give 48 headings around the circle. On the lattice, dots mark the shortest integer displacement on each ray.

## More directions under looser definitions

The [relaxed definition in problem #13](../13/README.md#relaxed-definition) may allow more directions. An example of this being possible on a square lattice is a [Phi line](https://conwaylife.com/wiki/Phi_line) engine in Conway's Game of Life, built by Brett Berger in 2022: it emits gliders in a line whose slope is φ (the golden ratio), an irrational number.
