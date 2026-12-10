# Existence of a "Kobra" in Minecraft Beta 1.5 with the Piston mod

## Statement

This is a modded Minecraft problem. The target is Minecraft Java Edition Beta 1.5_01 with Hippoplatimus's Piston mod, rather than vanilla Minecraft or Java Edition release 1.5.

Investigate whether the mod's piston mechanics allow a Kobra-style, infinitely extendable piston bridge and compatible extensions. Here, infinitely extendable means that the design can be enlarged by repeating sections, with no fixed upper bound imposed by its construction. A single working bridge of a fixed size does not establish this property.

## Goal

Construct an infinitely extendable piston bridge and compatible extensions in Minecraft Java Edition Beta 1.5_01 using Hippoplatimus's Piston mod.

Specify the exact mod release, how the bridge is activated and controlled, and how additional sections and extensions are connected. Demonstrate the construction and explain why its repeating sections continue to work as the bridge is enlarged. Document any required entities, stationary infrastructure, or special initialization.

## Historical background

On 21 May 2009, Notch briefly mentioned `Pulley1` and `Pulley2` in a [post about planned tile types](https://web.archive.org/web/20110302005746/http://notch.tumblr.com/post/110762705/my-list-on-tile-types-so-far).

Hippoplatimus later created the Piston mod during Beta 1.3. The mod helped inspire the pistons subsequently added to vanilla Minecraft, and Hippoplatimus and DiEvAl are credited under Additional Programming. This makes the mod an interesting predecessor to vanilla piston technology, although its mechanics must be investigated on their own terms.

Beta 1.5 is the historical target because it combines the Piston mod with detector rails. Early examples of moving piston constructions include:

- [Lumpa's piston worm](https://youtu.be/Qr-7V61d74E), published on 27 May 2011, before vanilla pistons arrived in Beta 1.7.
- [Panzerkern's piston bridge](https://youtu.be/cmyEi-GyB0E).

These examples motivate investigating a complete bridge and extension system in the mod; they do not by themselves settle the goal above.

## Installation

The setup used for this project was a Beta 1.5_01 instance launched with [MultiMC](https://multimc.org/), with the files from the matching mod archives copied into the instance's Minecraft jar. This setup was not successfully reproduced with the vanilla launcher.

- [ModLoader downloads](https://mcarchive.net/mods/modloader).
- [Piston mod downloads](https://mcarchive.net/mods/pistons). Choose a release listed for Beta 1.5_01; several mod releases are archived, so record which one you use.
- [Single Player Commands downloads](https://mcarchive.net/mods/singleplayercommands), for building and experimenting.

## Further references

- [Hippoplatimus's YouTube channel](https://www.youtube.com/@Hippoplatimus), including experiments related to movable block technology.
- [Hippoplatimus's Minecraft Forum profile](https://www.minecraftforum.net/members/Hippoplatimus).
- [Original Piston mod forum thread](https://www.minecraftforum.net/forums/mapping-and-modding-java-edition/minecraft-mods/1272764-1-1-piston-patch-updated-for-1-1).
- [Additional project video](https://youtu.be/VRIzG1Iu9LI).
