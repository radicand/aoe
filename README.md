<p align="center">
  <img src="doc/images/icon.png" alt="Dawn of Antiquity Icon" width="140" />
</p>

<h1 align="center">Dawn of Antiquity</h1>

<p align="center">
  <strong>A 100% standalone, free, open-source, and royalty-free ancient-world isometric RTS</strong>
</p>

Inspired by classic ancient-era real-time strategy games (*Age of Empires* and *The Rise of Rome*), **Dawn of Antiquity** requires **no original game files, binaries, or proprietary assets**. Everything needed to build and play out of the box—C++17 engine, period-accurate isometric buildings and units, articulated animations, terrain, UI, icons, sound effects, and MIDI music—is included directly in this repository.

---

## Screenshots

*All screenshots below are captured directly from the bundled open-source asset pack with zero proprietary files.*

![Main Menu](doc/images/main_menu.png)

| Stone Age Settlement & Gathering | Bronze Age Army & Siege Workshop |
| :---: | :---: |
| ![Stone Age Settlement](doc/images/stone_age.png) | ![Bronze Age Army](doc/images/bronze_army.png) |

| Iron Age Metropolis & Colossus Wonder | Mediterranean Coast & Roman Academy |
| :---: | :---: |
| ![Iron Age Metropolis & Colossus Wonder](doc/images/gameplay.png) | ![Mediterranean Coast & Roman Academy](doc/images/coastal_city.png) |

| Egyptian Iron Age City & Great Pyramid Wonder | Victory & Post-Game Achievements Screen |
| :---: | :---: |
| ![Egyptian Iron Age City & Great Pyramid Wonder](doc/images/egyptian_city.png) | ![Victory & Post-Game Achievements Screen](doc/images/achievements.png) |

---

## Project Goals

This repository began as a fork of [FolkertVanVerseveld/aoe](https://github.com/FolkertVanVerseveld/aoe) and has since diverged substantially in scope and direction. Our primary goals are:

1. **Fully Standalone FOSS Playability** — Clone, compile, and play immediately with zero dependence on original executables, installers, or copyrighted artwork.
2. **Royalty-Free Open Assets** — Ship a cohesive, completely original pre-rendered isometric asset pack (`assets/`) covering every age, architectural set, unit class, animation, icon, terrain tile, and soundtrack.
3. **Classic Ancient-RTS Mechanics** — Faithfully recreate the feel, pacing, economy, combat, civilization bonuses, and technology progression of classic ancient-world RTS games using publicly available game design rules and unit statistics.
4. **Modern Cross-Platform Native Engine** — Clean C++17 codebase built on SDL3, OpenGL 3, Dear ImGui, and embedded TinySoundFont/Vorbis audio, running natively on macOS, Linux, and Windows.

---

## Features

### Complete Open-Source Asset Pack (`assets/`)
* **Four Historical Ages** — Distinct visual progression from **Stone Age** (mammoth-tusk & hide shelters, log-stilt granaries, thorn corrals) and **Tool Age** (wattle-and-daub, timber halls, fieldstone walls) through **Bronze Age** and **Iron Age** monumental stone architecture.
* **Five Architectural Styles** — Bespoke building sets and Wonders across **Egyptian**, **Mesopotamian**, **Greek**, **East Asian**, and **Roman** cultures, spanning all **16 civilizations**.
* **Articulated Unit Animations** — Hand-illustrated 4-frame × 5-direction sprite sheets for Villager tasks (walking, chopping wood, mining, foraging, farming, hunting, fishing, building) and combat archetypes (Clubman, Axeman, Short/Broad Swordsman, Legion, Archer, Hoplite, Cavalry, Priest), plus smooth wheel-rolling and recoil animations for siege weapons and chariots.
* **74 Unique Technology Icons & Custom HUD** — Bespoke painted icons for every researchable technology, unit, building, and civilization UI theme.
* **Living World & Destruction** — Seamless grass, desert, shoreline, and deep water terrain; varied stone quarries, gold outcrops, berry bushes, and forests; huntable wildlife (gazelles, lions, wild elephants, alligators) with butchered carcass states; animated fire, smoke, waving pennants, arcing siege boulders with impact bursts, and size-matched destroyed building rubble (`1×1` through `5×5`).
* **Bundled Audio** — Original ancient-world MIDI soundtrack (`music1.mid`–`music9.mid`, `open.mid`, `won.mid`, `lost.mid`) synthesized via an embedded General MIDI SF3 SoundFont (`antiquity_gm.sf3`) with stereo hall reverb, paired with prioritized spatial CC0 foley sound effects, terrain ambience, unit voice lines, and chat taunts.

### Gameplay & Engine
* **16 Civilizations** with unique civilization bonuses displayed on setup screens and applied to both players and AI.
* **Complete Unit Roster** — Villagers, infantry lines, archers & slingers, cavalry, camel riders, chariots & scythe chariots, war & armored elephants, priests, wheeled siege (stone throwers, catapults, ballistas, helepolis), and naval units (fishing boats, transports, galleys, fire galleys, juggernauts).
* **Skirmish, AI & Multiplayer** — Procedurally generated random maps, fog of war, isometric minimap, computer AI opponents, local/LAN & hardened WebRTC P2P multiplayer, Wonder countdown victory, Trade Ship dock-to-dock trading, delayed siege boulders with splash damage, walkable farms, melee strike follow-through, villager auto-build chaining, and classic singleplayer chat cheats (press `Enter` in-game).
* **Polished HUD & Post-Game Achievements** — 2×5 command grid with active training/research progress bars and queue badges, click-to-cancel queues, building/training hotkeys, idle villager alert badge and `.` hotkey (select all idle villagers and cycle camera), human-owned move-to markers, quit confirmation dialogs, and a full tabbed **Achievements & Timeline** screen (Summary, Military, Economy, Religion, Technology, and Timeline graphs with player awards).
* **Formations** — Groups move in a Line (rows that face where they go), Staggered or Clump formation (`F`). Every unit gets its own place, and a line can march at the speed of its slowest unit.
* **Attack-Move** — Tap `A` and left-click: units fight everything on the way and then continue. `Q` switches what they go for first: units, buildings or whatever is closest. Hold `A` to move the camera.
* **Smart Villagers** — Smart Seek sends villagers to the next deposit of the same resource when theirs runs out. Up to 10 villagers hide in a tower: right-click it, press `G` (all villagers if nothing is selected), or let them run there by themselves when enemies come close. `R` sends them back to what they were doing.
* **Groups, Rally Points & Game Speed** — `Ctrl`+`1`–`9` saves a group and `1`–`9` selects it. Left-click the ground with a building selected to set where its units go. Queue different units in one building, pause with `F3`, and play at 0.5× to 2× speed.
* **Saved Games** — *Menu → Save Game* or `F5` (quick save) keeps a complete single player match, and *Single Player → Saved Game* continues it. The game also saves by itself every five minutes. Every match has a single save, always at its latest point.
* **Optional Legacy Asset Loader** — Although completely unnecessary to play, the bounds-checked legacy DRS/SLP/PE/scenario loader remains intact for users who own original retail files and want to load them optionally.

---

## Quick Start

### 1. Install Dependencies

**macOS (Homebrew)**
```bash
brew install cmake sdl3 epoll-shim pkg-config
```

**Ubuntu / Debian**
```bash
sudo apt install build-essential cmake pkg-config libsdl3-dev libgl-dev
```

**Fedora**
```bash
sudo dnf install gcc-c++ cmake pkgconf-pkg-config SDL3-devel mesa-libGL-devel
```

**Windows**
Install Visual Studio (C++17), CMake, and `sdl3` via `vcpkg`. See [INSTALL](INSTALL) for detailed notes.

### 2. Build & Run

On **macOS**:
```bash
./build.sh
./run.sh
```

On **Linux / other platforms**:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
./build/empires
```

The engine automatically discovers and loads the bundled `assets/` pack on startup—no configuration or external files are required.

### Optional: Custom / Legacy Asset Directory

To point the engine at a custom asset pack (or an optional retail data directory), set `AOE_GAME_DIR` or configure `game_directory` in `config.ini`:

```bash
AOE_GAME_DIR=/path/to/custom/assets ./build/empires
```

---

## Repository Structure

| Path | Description |
| :--- | :--- |
| `assets/` | Standalone open-source asset pack (`manifest.ini`, `audio.ini`, buildings, units, nature, terrain, UI, backgrounds, SF3 SoundFont, MIDI music, SFX, and voice taunts) |
| `game/` | C++17 game engine, world simulation, AI, networking, ImGui HUD, OpenGL renderer, and `NativeAssetAdapter` |
| `doc/` | User guide ([doc/user_guide.md](doc/user_guide.md)), tech tree reference ([doc/tech_tree.md](doc/tech_tree.md)), cheats ([doc/cheats.md](doc/cheats.md)), and screenshots |
| `tests/` | Automated headless/windowed playtest scripts |
| `tools/` | Asset generation scripts (SoundFont, MIDI music, SFX, voices), inspection, validation, and tech-tree utilities |

---

## Testing

You can drive automated playtests against the standalone open asset pack using `playtest.sh`:

```bash
AOE_GAME_DIR="$PWD/assets" ./playtest.sh < tests/gather_build.txt
```

To run the full automated regression suite:

```bash
./test.sh
```

---

## License & Acknowledgments

* Engine source code is licensed under the **Apache License 2.0** (see [LICENSE](LICENSE)).
* Originally forked from [Folkert Van Verseveld's open-source AoE engine](https://github.com/FolkertVanVerseveld/aoe) and built with [SDL3](https://libsdl.org/), [Dear ImGui](https://github.com/ocornut/imgui), [TinySoundFont](https://github.com/schellingb/TinySoundFont), [TinyMidiLoader](https://github.com/schellingb/TinySoundFont), [stb_vorbis](https://github.com/nothings/stb), [miniz](https://github.com/richgel999/miniz), and [Tracy](https://github.com/wolfpld/tracy). Audio asset credits and licenses are listed in [`assets/music/CREDITS.md`](assets/music/CREDITS.md) and [`assets/sfx/CREDITS.md`](assets/sfx/CREDITS.md).
* *Disclaimer: This is an independent, non-commercial, free and open-source project inspired by classic ancient-era real-time strategy games. It contains no copyrighted code or assets from Microsoft or Ensemble Studios, and is not affiliated with or endorsed by Microsoft. All trademarks belong to their respective owners.*
