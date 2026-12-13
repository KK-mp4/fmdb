<div align="center">
  <img src="web/fmdb-logo.webp" alt="Flying Machine DB logo" style="width:25%; image-rendering: pixelated;" onerror="this.style.display='none';">
  <h1>[WIP] Flying Machine DB</h1>
</div>

## Catalog for Minecraft Java Edition engines

[![DeepWiki](https://deepwiki.com/badge.svg)](https://deepwiki.com/KK-mp4/fmdb)

> [!WARNING]
> This archive is still in active development phase and may contain incorrect information, please check everything yourself before making any decisions.

## Introduction

For many years every time I had to design some flying machine I always had to reserve a lot of time to search for existing designs that fit the given problem. To make the job easier I created a lot of [playlists on YouTube](https://www.youtube.com/@_KK/playlists) for each category of flying machines. Multiple Discord servers also contain many interesting designs:

- [Slimestone Tech Archive](https://discord.gg/njpAkGb5tc)
- [Slimeless Tech Hub](https://discord.gg/D6xSnEQYgu)

Recently I saw an archive for computational redstone - [RedstoneDB](https://redstonedb.com) by [benburk](https://github.com/benburk) and it was exactly what I envisioned for the flying machine archive. It inspired me to finally stop procrastinating and start working on this project.

> [!NOTE]
> Contributions are welcome. See the [contribution guide](CONTRIBUTING.md) for how to add flying machines, submit Lean proofs, or update simulators.

## Functionality

### Exploration

To make your life easier advanced search options are available:

- GraphQL query input box, allowing you to search for very specific flying machines
- Pareto frontier allows you to choose between multiple criteria on your filtered flying machine list
- Timeline allows you to explore history of flying machines and other important events
- Designers page allows you to find and subscribe to people, who make flying machine history

### Import

During flying machine import it gets simulated in multiple C/C++ engines:

- [1.12.2 by Xcom](https://github.com/X-com/slimestone-AI)
- [1.8.9, 1.12.2, 1.15.2 and 26.3 by Dryhb](https://github.com/Dryhb/Lean-MineCraft-Model)

Calculated stats:

- **Movement modes** - each repeating movement's displacement and cycle length in game ticks.
- **Movement directions and speed** - the number of distinct directions and the speed of each mode, calculated from its displacement and cycle length. Speed uses Manhattan distance at 20 game ticks per second.
- **Working orientations** - rotations and reflections in which each movement mode still works.
- **Minimal push limit** - the largest number of blocks moved by a single piston push or pull during startup and a repeating cycle. The machine-wide value is the largest across its modes.
- **Pinhole size** - the number of cells in the machine's projected footprint along its direction of travel, including clearance for slime and honey blocks and piston heads.
- **Active** - whether the machine resumes flying after a wall that stopped it is removed. It can currently only be proven "No" or left undecided, because the engines cannot remove blocks mid-run.
- **Lightning proof** - whether lightning-lit fire or snow cannot disturb the machine while it flies, decided from its blocks.
- **Self returning** - whether the machine flies back the way it came after hitting an immovable wall, without outside help.
- **Dimensions** - the width, height and length of the occupied block bounding box.
- **Block count and palette** - the total number of blocks and the count of each block type.
- **Assumed Minecraft Java Edition version support** - an estimated minimum version based on the source blocks; it does not guarantee gameplay compatibility.

## Contributors

<a href="https://github.com/KK-mp4/fmdb/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=KK-mp4/fmdb" alt="GitHub contributors" />
</a>
