# Constructing an aperiodic flying machine

## Statement

We define a flying machine as a non-empty (contains at least one block) set of blocks that moves when activated, with all of its blocks remaining in the machine.

We define P(t) as the period of the machine at time t. A period requires the machine to come back to the same state. Time may be counted in units larger than a game tick.

**A flying machine is aperiodic if its period function P(t) is not itself periodic.**

A machine that never comes back to an earlier state, even up to a displacement, cannot be a flying machine in the strict sense. It is acceptable here if it fits a looser definition, such as the [relaxed or loose ones](../13/README.md#relaxed-definition).

## Goal

Construct an aperiodic flying machine:
 * Weak version: a flying machine with no constant period
 * Full version: a flying machine whose period function P(t) is not periodic

Sub-goal: prove that every periodic period function is constant. The idea is that the evolution is deterministic, so once the machine comes back to a state, it loops.

Further questions: how complex can the period function be?
 * Can P(t) grow faster than any simple formula?
 * Can there be a machine for which no algorithm can predict whether a given period will ever appear? This needs the machine to work like a universal computer, which may be possible since we can have movable computers.
 * Can P(t) be so irregular that no fixed-memory rule reading the digits of t can produce it?

## How to start

Nonlinear machines, such as [relaxed flying machines](../13/README.md#relaxed-definition) with growing gaps, break constant periodicity.

Some fast flying machines push and pull with timings of 3 and 4 game ticks. These are not different periods in the sense above, as the machine looks different at each step and has not come back to the same state.
