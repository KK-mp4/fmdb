# Constructing a slimeball-less quadridirectional flying machine

## Goal

Build a flying machine that can travel north, east, south and west without using any slimeballs. It may use honey blocks. It must run without sticky pistons or slime blocks.

## Statement

Use the same build for all four directions. After the initial activation, the machine must repeat its movement cycle in the chosen direction without further external updates.

## Previous attempt

[KK](/designers?id=311) built an expandable quadridirectional horizontal engine for Minecraft Java Edition 1.15 and later. Updating one of the four BUDed pistons at the edges moves the engine one block in the corresponding direction. Each step needs another update.

[Download KK's manual-update engine](assets/1.litematic)

## How to start

Can the engine use the motion of its own blocks to trigger the next step? Try routing an update back to the selected piston once the engine has moved one block.
