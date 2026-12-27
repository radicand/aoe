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

| Iron Age Metropolis & Colosseum Wonder | Mediterranean Coast & Quarries |
| :---: | :---: |
| ![Iron Age Metropolis](doc/images/gameplay.png) | ![Mediterranean Coastal City](doc/images/coastal_city.png) |

![Egyptian Iron Age City & Great Pyramid Wonder](doc/images/egyptian_city.png)

---

## Project Goals

This repository began as a fork of [FolkertVanVerseveld/aoe](https://github.com/FolkertVanVerseveld/aoe) and has since diverged substantially in scope and direction. Our primary goals are:

1. **Fully Standalone FOSS Playability** — Clone, compile, and play immediately with zero dependence on original executables, installers, or copyrighted artwork.
2. **Royalty-Free Open Assets** — Ship a cohesive, completely original pre-rendered isometric asset pack (`assets/`) covering every age, architectural set, unit class, animation, icon, terrain tile, and soundtrack.
3. **Classic Ancient-RTS Mechanics** — Faithfully recreate the feel, pacing, economy, combat, civilization bonuses, and technology progression of classic ancient-world RTS games using publicly available game design rules and unit statistics.
4. **Modern Cross-Platform Native Engine** — Clean C++17 codebase built on SDL3, OpenGL 3, Dear ImGui, and FluidSynth, running natively on macOS, Linux, and Windows.

---

## Features

### Complete Open-Source Asset Pack (`assets/`)
* **Four Historical Ages** — Distinct visual progression from **Stone Age** (mammoth-tusk & hide shelters, log-stilt granaries, thorn corrals) and **Tool Age** (wattle-and-daub, timber halls, fieldstone walls) through **Bronze Age** and **Iron Age** monumental stone architecture.
* **Five Architectural Styles** — Bespoke building sets and Wonders across **Egyptian**, **Mesopotamian**, **Greek**, **East Asian**, and **Roman** cultures, spanning all **16 civilizations**.
* **Articulated Unit Animations** — Hand-illustrated 4-frame × 5-direction sprite sheets for Villager tasks (walking, chopping wood, mining, foraging, farming, hunting, fishing, building) and combat archetypes (Clubman, Axeman, Short/Broad Swordsman, Legion, Archer, Hoplite, Cavalry, Priest), plus smooth wheel-rolling and recoil animations for siege weapons and chariots.
* **74 Unique Technology Icons & Custom HUD** — Bespoke painted icons for every researchable technology, unit, building, and civilization UI theme.
* **Living World & Destruction** — Seamless grass, desert, shoreline, and deep water terrain; varied stone quarries, gold outcrops, berry bushes, and forests; huntable wildlife (gazelles, lions, wild elephants, alligators) with butchered carcass states; animated fire, smoke, waving pennants, arcing siege boulders with impact bursts, and size-matched destroyed building rubble (`1×1` through `5×5`).
* **Bundled Audio** — Royalty-free MIDI soundtrack (menu, gameplay, victory, defeat) synthesized via FluidSynth.

### Gameplay & Engine
* **16 Civilizations** with unique civilization bonuses displayed on setup screens and applied to both players and AI.
* **Complete Unit Roster** — Villagers, infantry lines, archers & slingers, cavalry, camel riders, chariots & scythe chariots, war & armored elephants, priests, wheeled siege (stone throwers, catapults, ballistas, helepolis), and naval units (fishing boats, transports, galleys, fire galleys, juggernauts).
* **Skirmish, AI & Multiplayer** — Procedurally generated random maps, fog of war, isometric minimap, computer AI opponents, local/LAN multiplayer, walkable farms, idle villager alerts, target flashes, click-to-cancel training queues, building/training hotkeys, and classic singleplayer chat cheats (press `Enter` in-game).
* **Optional Legacy Asset Loader** — Although completely unnecessary to play, the legacy DRS/SLP loader remains intact for users who own original retail files and want to load them optionally.

---

## Quick Start

### 1. Install Dependencies

**macOS (Homebrew)**
```bash
brew install cmake sdl3 fluid-synth epoll-shim pkg-config
```

**Ubuntu / Debian**
```bash
sudo apt install build-essential cmake pkg-config libsdl3-dev libfluidsynth-dev libgl-dev
```

**Fedora**
```bash
sudo dnf install gcc-c++ cmake pkgconf-pkg-config SDL3-devel fluidsynth-devel mesa-libGL-devel
```

**Windows**
Install Visual Studio (C++17), CMake, and dependencies (`sdl3`, `fluidsynth`) via `vcpkg`. See [INSTALL](INSTALL) for detailed notes.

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
| `assets/` | Standalone open-source asset pack (`manifest.ini`, buildings, units, nature, terrain, UI, backgrounds, MIDI music) |
| `game/` | C++17 game engine, world simulation, AI, networking, ImGui HUD, OpenGL renderer, and `NativeAssetAdapter` |
| `doc/` | User guide ([doc/user_guide.md](doc/user_guide.md)), tech tree reference ([doc/tech_tree.md](doc/tech_tree.md)), cheats ([doc/cheats.md](doc/cheats.md)), and screenshots |
| `tests/` | Automated headless/windowed playtest scripts |
| `tools/` | Inspection, validation, and tech-tree utilities |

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
* Originally forked from [Folkert Van Verseveld's open-source AoE engine](https://github.com/FolkertVanVerseveld/aoe) and built with [SDL3](https://libsdl.org/), [Dear ImGui](https://github.com/ocornut/imgui), [FluidSynth](https://www.fluidsynth.org/), [miniz](https://github.com/richgel999/miniz), and [Tracy](https://github.com/wolfpld/tracy).
* *Disclaimer: This is an independent, non-commercial, free and open-source project inspired by classic ancient-era real-time strategy games. It contains no copyrighted code or assets from Microsoft or Ensemble Studios, and is not affiliated with or endorsed by Microsoft. All trademarks belong to their respective owners.*
