# Age of Empires Free Software Remake

*All copyrighted material and trademarks belong to their respective owners. This
is an educational non-profit fork of
[FolkertVanVerseveld/aoe](https://github.com/FolkertVanVerseveld/aoe), worked
on in free time.*

## Preview

![Main Menu](doc/images/main_menu.png)
![Gameplay](doc/images/gameplay.png)

## Overview

This repository is a fork of
[Folkert Van Verseveld's original AoE remake](https://github.com/FolkertVanVerseveld/aoe).
The goal remains the same: an educational, free-time effort to create a
cross-platform, modernized, runnable port of Microsoft's original Age of Empires
and the Rise of Rome expansion—including multiplayer—staying as true to the
original as possible.

It takes advantage of modern technology and APIs while mimicking the Windows API
and the Genie game engine for compatibility reasons, referencing
[dcostap](https://github.com/dcostap/aoe1-decomp)'s repository source for data
layouts and game rules. A couple of tools are
also included to verify, test, and inspect the original data files.

You still need to own an original legitimate copy of Age of Empires (and
optionally The Rise of Rome expansion) in order to run this program, since you
need the original game data to run the game. When Rise of Rome's `DATA2/`
directory is present, the engine automatically overlays its sprites, icons,
sounds, strings, civilizations, units, and tech tree.

Community free assets are not supported at the moment, but there are tools
included if you want to make your own. It is not recommended to create your own
at the moment because we haven't figured out what all resources are needed for
and what dimensions, colors etc. the game expects.

## User Guide

A simple, incomplete user guide is available [here](doc/user_guide.md).

## Status

Singleplayer and multiplayer skirmish gameplay are functional, with Rise of Rome
expansion support (16 civilizations, civilization base bonuses, 127 technologies,
and the 5 RoR units: Slinger, Camel Rider, Scythe Chariot, Armored Elephant, and
Fire Galley). Recent additions include:
* Automatic `DATA2/` overlay loading for Rise of Rome assets and strings
* All 16 civilization base bonuses (applied to players and AI) shown on setup screens
* Reference tech tree and validator ([doc/tech_tree.md](doc/tech_tree.md) and `tools/extract_tech_tree.py`)
* Isometric minimap with fog of war, building/training hotkeys, idle villager badge, target assignment flashes, walkable farms, and click-to-cancel training queue
* Ranged reload pacing, catapult splash damage, and arcing projectile animations

See the [upstream project](https://github.com/FolkertVanVerseveld/aoe) and
[this fork](https://github.com/radicand/aoe) for the most up-to-date info.

## Support

The following operating systems are supported:
* Windows 10 and above
* macOS Sequoia 15.7.7

The following Linux distributions are supported:
* Fedora 44
* Ubuntu 22 and above

Other Linux distribution or older OS versions just might work, but your milage
may vary. The listed ones are tested and actively maintained. For more
information how to install and run AoE, see [INSTALL](INSTALL).

## Troubleshooting

Make sure you own a legitimate copy of the original Age of Empires or Rise of
Rome expansion and you have specified the root directory to AoE (RoR) correctly.
See [known issues and bugs](BUGS.md) for more details.

## Links

* [This fork](https://github.com/radicand/aoe) on GitHub.
* [Original upstream project](https://github.com/FolkertVanVerseveld/aoe) by Folkert Van Verseveld on GitHub.
* [Upstream issue tracker](https://github.com/FolkertVanVerseveld/aoe/issues) on GitHub.
* [Related projects](related.md)
* [Order the game from Amazon](https://duckduckgo.com/?q=age+of+empires+!amazon&t=canonical&ia=web)
