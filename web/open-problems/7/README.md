# Existence of a quadridirectional flying machine in Minecraft 1.8

## Statement

We define a quadridirectional flying machine as a non-empty block configuration that has at least four different displacement vectors that have each at least one movement mode.

A quadridirectional flying machine exists in 1.11+ but the question for 1.8 is still open.

## Goal

Construct a flying machine with at least four distinct directions of travel in Minecraft Java Edition 1.8, or prove that no such machine exists.

## How to start

Empirical evidence on 1.11+ suggests that four orthogonal directions are the easiest way to meet the criteria.
For example, try north, east, south and west, or north, south, up and down.

Use this catalog filter to look for candidates.

```text
{ and: [
  { direction_count: { gte: 4 } }
  { assumed_mcje_version_support: { in: ["Beta 1.7+","1.5+","1.8+"] } }
] }
```
