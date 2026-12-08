# Does a unidirectional horizontal flying machine with a slimeball cost of at most 4 exist?

## Statement

In Minecraft Java Edition 1.8 and later, crafting a [slime block](https://minecraft.wiki/w/Slime_Block#Crafting) requires 9 slimeballs, and crafting a [sticky piston](https://minecraft.wiki/w/Sticky_Piston#Crafting) requires 1 slimeball. Define the slimeball cost of a flying machine as the total number of slimeballs required to craft its components.

## Goal

Construct a unidirectional horizontal flying machine with a slimeball cost of at most 4, or prove that no such machine exists. In particular, such a machine cannot contain a slime block and can contain at most 4 sticky pistons.

## Known upper bound

On 28 October 2024, DividedByZero and Shinji discovered a unidirectional horizontal flying machine with a slimeball cost of 5, using 5 sticky pistons [[1]](https://discord.com/channels/770358260905148416/964947217658044436/1300472655417180160). This establishes an upper bound of 5 slimeballs for the minimum cost.

The original engine runs at 25 game ticks per cycle (25 gt/cycle). DividedByZero and Shinji also built engines running at 22 and 18 gt/cycle, each using 5 sticky pistons and retaining the same slimeball cost of 5.

### 25 gt/cycle

![Horizontal flying machine with 5 sticky pistons, 25 gt/cycle, by DividedByZero and Shinji](images/5%20sticky%2025gt.webp)

### 22 gt/cycle

![Horizontal flying machine with 5 sticky pistons, 22 gt/cycle, by DividedByZero and Shinji](images/5%20sticky%2022gt.webp)

### 18 gt/cycle

![Horizontal flying machine with 5 sticky pistons, 18 gt/cycle, by DividedByZero and Shinji](images/5%20sticky%2018gt.webp)
