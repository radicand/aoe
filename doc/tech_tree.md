# Age of Empires: The Rise of Rome (1998) — Civilization Tech Tree & Bonuses

Generated deterministically from retail `AOEX/GAME/DATA2/EMPIRES.DAT` (VER 3.7, 16 civilizations, 127 techs) via `tools/extract_tech_tree.py`.

## Civilizations & Base Bonuses (IDs `0..15`)

| ID | Bit | Civilization | Short | Base Bonuses |
|---:|---:|---|---|---|
| 0 | `0x0001` | Egyptian | `Egy` | Chariot/Chariot Archer +33% HP; Priests +3 range/LOS; Gold Miners +20% gather |
| 1 | `0x0002` | Greek | `Grk` | Academy units +30% speed; Warships +30% speed |
| 2 | `0x0004` | Babylonian | `Bab` | Walls & Towers 2x HP; Stone Miners +20% gather; Priests recharge faster |
| 3 | `0x0008` | Assyrian | `Ass` | Villagers +30% speed; Archers fire ~25% faster |
| 4 | `0x0010` | Minoan | `Min` | Ships -30% cost; Composite Bowman +2 range/LOS; Farms +60 food |
| 5 | `0x0020` | Hittite | `Hit` | Stone Thrower/Catapult line 2x HP; Archers +1 attack; Warships +4 range/LOS |
| 6 | `0x0040` | Phoenician | `Pho` | Elephants -25% cost; Woodcutters +30% gather |
| 7 | `0x0080` | Sumerian | `Sum` | Villagers +15 HP (40); Farms +250 food (2x); Catapults fire ~30% faster |
| 8 | `0x0100` | Persian | `Per` | Elephants +50% speed; Hunters +30% gather; Farms -75 food |
| 9 | `0x0200` | Shang | `Sha` | Villagers cost 35 food (-30%); Walls 2x HP |
| 10 | `0x0400` | Yamato | `Yam` | Cavalry/Chariot/Scout/Horse Archer -25% cost; Ships +30% HP; Villagers +30% speed |
| 11 | `0x0800` | Choson | `Cho` | Long Swordsman & Legion +80 HP; Towers +2 range/LOS; Priests -30% cost |
| 12 | `0x1000` | Roman | `Rom` | Buildings -15% cost (not Wonders); Towers -50% cost; Swordsmen attack +20% faster |
| 13 | `0x2000` | Carthaginian | `Car` | Elephants & Academy units +25% HP; Transports +30% speed; Fire Galley +25% attack |
| 14 | `0x4000` | Palmyran | `Pal` | Villagers cost 75 food, work +20% faster, +1 armor; Camel Riders +25% speed; Free Tribute |
| 15 | `0x8000` | Macedonian | `Mac` | Siege Workshop units -50% cost; Non-Priest units +2 LOS; Academy +2 pierce armor; 4x conversion resist |

## Visual Tech Trees (Rise of Rome)

### Military & Siege Lines
```mermaid
flowchart LR
  subgraph Barracks
    Clubman --> Axeman --> ShortSword["Short Swordsman"] --> BroadSword["Broad Swordsman"] --> LongSword["Long Swordsman"] --> Legion
    Slinger["Slinger (Tool)"]
  end
  subgraph Archery["Archery Range"]
    Bowman --> ImpBow["Improved Bowman"] --> CompBow["Composite Bowman"]
    ChariotArch["Chariot Archer (Wheel)"]
    HorseArch["Horse Archer"] --> HeavyHorseArch["Heavy Horse Archer"]
    EleArch["Elephant Archer"]
  end
  subgraph Stable
    Scout
    Chariot["Chariot (Wheel)"] --> Scythe["Scythe Chariot (Iron)"]
    Camel["Camel Rider (Bronze)"]
    Cavalry --> HeavyCav["Heavy Cavalry"] --> Cataphract
    WarEle["War Elephant"] --> ArmEle["Armored Elephant (Iron)"]
  end
  subgraph Academy
    Hoplite --> Phalanx --> Centurion
  end
  subgraph Siege["Siege Workshop"]
    StoneThrower["Stone Thrower"] --> Catapult --> HeavyCatapult["Heavy Catapult"]
    Ballista --> Helepolis
  end
```

### Naval & Fortification Lines
```mermaid
flowchart LR
  subgraph Dock
    ScoutShip["Scout Ship (Tool)"] --> WarGalley["War Galley (Bronze)"] --> Trireme["Trireme (Iron)"]
    FireGalley["Fire Galley (Iron)"]
    LightTrans["Light Transport (Tool)"]
    FishShip["Fishing Ship (Bronze)"]
    TradeShip["Merchant Ship (Bronze)"]
  end
  subgraph Granary
    SmallWall["Small Wall (Tool)"] --> MedWall["Medium Wall (Bronze)"] --> FortWall["Fortified Wall (Iron)"]
    WatchTower["Watch Tower (Tool)"] --> SentryTower["Sentry Tower (Bronze)"] --> GuardTower["Guard Tower (Iron)"] --> BallistaTower["Ballista Tower (Iron)"]
  end
```

## Per-Civilization Availability Matrix (16 Civs, Transitive Closure)

`Y` = available, `.` = unavailable.

### Academy

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 29 |  | 0s | Y | Y | Y | Y | Y | Y | . | Y | . | Y | Y | Y | Y | Y | Y | Y | `0xfebf` |
| 73 | Phalanx | 90s | . | Y | . | . | Y | Y | Y | Y | . | . | Y | . | Y | Y | Y | Y | `0xf4f2` |
| 79 | Centurion | 150s | . | Y | . | . | Y | Y | Y | Y | . | . | Y | . | Y | Y | . | Y | `0xb4f2` |
| 82 |  | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 83 |  | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 84 |  | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 85 |  | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 86 |  | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 87 |  | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 99 |  | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 104 |  | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |

### Archery Range

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 38 | Advanced Horse Archer | 150s | . | . | . | . | . | Y | . | Y | Y | Y | Y | . | . | . | Y | Y | `0xc7a0` |
| 56 | Improved bow | 60s | Y | . | Y | . | Y | . | Y | . | Y | Y | Y | Y | Y | Y | Y | Y | `0xff55` |
| 57 | Composit bow | 100s | Y | . | Y | . | Y | . | Y | . | Y | Y | Y | . | . | . | Y | Y | `0xc755` |
| 59 | Chariot Archer | 0s | Y | . | Y | Y | . | Y | Y | Y | . | Y | . | . | . | . | Y | . | `0x42ed` |
| 60 | Horse Archer | 0s | . | . | Y | Y | . | Y | . | Y | Y | Y | Y | Y | . | Y | Y | Y | `0xefac` |
| 61 | Elephant Archer | 0s | Y | . | . | . | . | Y | Y | . | Y | . | . | . | . | Y | . | . | `0x2161` |

### Barracks

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 63 | Axe | 40s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 64 | Short Sword | 50s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 65 | Broad Sword | 80s | . | . | Y | Y | Y | Y | Y | Y | Y | Y | . | Y | Y | Y | Y | Y | `0xfbfc` |
| 66 | Long Sword | 90s | . | . | Y | Y | Y | . | Y | Y | Y | . | . | Y | Y | Y | . | . | `0x39dc` |
| 77 | Legion | 150s | . | . | Y | Y | . | . | Y | . | Y | . | . | Y | Y | . | . | . | `0x194c` |
| 123 | Slinger | 0s | Y | Y | Y | . | Y | . | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffd7` |

### Dock

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 1 | Light Transport | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 3 | Small War Ship | 0s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 4 | Fishing Ship | 30s | Y | Y | Y | Y | Y | . | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffdf` |
| 5 | Medium War Ship | 75s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 6 | Merchant Ship | 60s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 7 | Trireme | 100s | Y | Y | . | Y | Y | . | Y | Y | Y | . | Y | Y | Y | Y | Y | Y | `0xfddb` |
| 8 | Heavy Transport | 75s | Y | Y | . | . | Y | . | Y | . | Y | . | Y | . | Y | Y | . | Y | `0xb553` |
| 9 | Trireme with Catapult | 100s | Y | Y | . | . | Y | . | Y | . | Y | . | Y | . | Y | . | . | Y | `0x9553` |
| 25 | Juggernaught | 180s | Y | Y | . | . | Y | . | Y | . | Y | . | Y | . | Y | . | . | . | `0x1553` |
| 118 | Naval Ram | 0s | . | . | Y | Y | . | Y | . | Y | . | Y | . | . | . | Y | Y | . | `0x62ac` |

### Government Center

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 34 | Nobility | 70s | Y | Y | Y | . | Y | Y | Y | Y | Y | Y | Y | . | Y | Y | Y | . | `0x77f7` |
| 35 | Engineering | 70s | Y | Y | Y | . | Y | Y | Y | Y | Y | . | Y | . | Y | Y | . | . | `0x35f7` |
| 37 | Alchemy | 100s | Y | Y | Y | . | Y | Y | Y | Y | Y | . | Y | . | . | Y | Y | Y | `0xe5f7` |
| 106 | Balistics | 60s | Y | Y | Y | Y | Y | Y | Y | Y | . | . | Y | Y | Y | Y | Y | Y | `0xfcff` |
| 112 | Architecture | 50s | Y | Y | Y | . | Y | Y | . | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffb7` |
| 113 | Aristocracy | 60s | Y | Y | Y | . | Y | Y | Y | Y | . | . | Y | . | Y | Y | . | Y | `0xb4f7` |
| 114 | Writing | 60s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 121 | Logistics | 60s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | . | Y | `0xbfff` |

### Granary

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 2 | Catapult Tower | 150s | Y | Y | Y | Y | . | Y | Y | Y | . | . | . | Y | . | Y | Y | Y | `0xe8ef` |
| 11 | Stone Wall | 10s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 12 | Sentry Tower | 30s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 13 | Medium Wall | 60s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 14 | Fortifications | 75s | Y | Y | Y | Y | . | Y | Y | Y | Y | Y | . | Y | Y | . | Y | . | `0x5bef` |
| 15 | Guard Tower | 75s | Y | Y | Y | Y | . | Y | Y | Y | Y | Y | . | Y | . | Y | Y | Y | `0xebef` |
| 16 | Watch Tower | 10s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |

### Market

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 28 | Wheel | 75s | Y | Y | Y | Y | Y | Y | Y | Y | . | Y | Y | Y | Y | Y | Y | . | `0x7eff` |
| 30 | Coinage | 60s | . | Y | Y | Y | Y | Y | Y | . | . | . | Y | Y | Y | Y | . | Y | `0xbc7e` |
| 31 | Plow | 75s | Y | Y | Y | Y | Y | Y | Y | Y | . | Y | Y | Y | Y | Y | . | Y | `0xbeff` |
| 32 | Artisanship | 80s | Y | Y | Y | Y | Y | Y | Y | Y | . | Y | Y | Y | Y | Y | Y | Y | `0xfeff` |
| 80 | Irrigation | 100s | Y | Y | Y | Y | Y | Y | Y | Y | . | Y | Y | Y | . | Y | . | Y | `0xaeff` |
| 81 | Domestication | 40s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 107 | Wood Working | 60s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 108 | Gold Mining | 50s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 109 | Stone Mining | 30s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 110 | Craftmanship | 100s | Y | Y | Y | Y | Y | Y | Y | . | . | Y | Y | Y | Y | Y | . | . | `0x3e7f` |
| 111 | Siege Craft | 60s | . | Y | Y | Y | Y | Y | . | Y | . | . | Y | Y | Y | . | Y | . | `0x5cbe` |

### Siege Workshop

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 27 | Helepolis | 150s | . | Y | . | Y | Y | . | . | . | . | Y | . | Y | Y | Y | . | . | `0x3a1a` |
| 36 | Massive Catapult | 150s | . | Y | Y | Y | Y | Y | . | Y | . | . | . | . | Y | . | Y | . | `0x50be` |
| 54 | Heavy Catapult | 100s | . | Y | Y | Y | Y | Y | . | Y | Y | Y | . | . | Y | . | Y | . | `0x53be` |
| 58 | Balista | 0s | . | Y | . | Y | Y | . | . | . | . | Y | . | Y | Y | Y | Y | Y | `0xfa1a` |

### Stable

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 68 | Chariot | 0s | Y | . | Y | Y | . | Y | Y | Y | . | Y | . | . | Y | . | Y | . | `0x52ed` |
| 69 | Cavalry | 0s | . | Y | Y | Y | Y | Y | Y | . | Y | Y | Y | Y | Y | Y | Y | Y | `0xff7e` |
| 70 | War Elephant | 0s | Y | . | . | . | . | Y | Y | Y | Y | . | . | . | . | Y | Y | Y | `0xe1e1` |
| 71 | Heavy Cavalry | 90s | . | Y | . | Y | . | . | . | . | Y | Y | Y | Y | . | Y | Y | Y | `0xef0a` |
| 78 | Cataphracts | 150s | . | . | . | Y | . | . | . | . | Y | Y | Y | Y | . | . | . | Y | `0x8f08` |
| 124 | Camel | 0s | Y | . | Y | Y | Y | Y | Y | Y | Y | Y | . | . | . | Y | Y | . | `0x63fd` |
| 125 | Armored Elephants | 150s | . | . | . | . | . | Y | Y | . | Y | . | . | . | . | Y | Y | Y | `0xe160` |
| 126 | Heavy Chariots | 150s | Y | . | Y | . | . | Y | Y | Y | . | Y | . | . | Y | . | Y | . | `0x52e5` |

### Storage Pit

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 40 | Leather Armor - Soldiers | 30s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 41 | Leather Armor - Archers | 30s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 42 | Leather Armor Mounted | 30s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 43 | Scale Armor - Soldiers | 60s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 44 | Scale Armor - Archers | 60s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 45 | Scale Armor - Cavalry | 60s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 46 | Tool Working | 40s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 47 | Bronze Shield | 50s | . | Y | Y | . | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xfff6` |
| 48 | Chain Mail - Soldiers | 75s | Y | Y | . | . | Y | Y | . | Y | Y | Y | Y | . | Y | . | Y | Y | `0xd7b3` |
| 49 | Chain Mail - Archers | 75s | Y | Y | . | . | Y | Y | . | Y | Y | Y | Y | . | Y | . | Y | Y | `0xd7b3` |
| 50 | Chain Mail - Cavalry | 75s | Y | Y | . | . | Y | Y | . | Y | Y | Y | Y | . | Y | . | Y | Y | `0xd7b3` |
| 51 | Metal Working | 75s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 52 | Metalurgy | 100s | Y | . | . | Y | Y | Y | . | . | Y | Y | Y | Y | Y | . | . | Y | `0x9f39` |
| 117 | Iron Shield | 75s | . | Y | . | . | Y | Y | Y | . | Y | Y | Y | . | Y | Y | Y | Y | `0xf772` |
| 122 | Tower Shield | 100s | . | Y | . | . | Y | Y | Y | . | Y | Y | . | . | Y | Y | . | Y | `0xb372` |

### Temple

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 18 | Afterlife | 75s | Y | Y | Y | Y | . | . | Y | . | Y | Y | Y | Y | . | Y | Y | . | `0x6f4f` |
| 19 | Monotheism | 75s | Y | . | Y | Y | . | . | Y | . | Y | Y | . | Y | Y | . | . | . | `0x1b4d` |
| 20 | Fanaticism | 60s | Y | Y | Y | Y | . | . | Y | . | Y | Y | . | Y | Y | . | Y | . | `0x5b4f` |
| 21 | Mysticism | 50s | Y | Y | Y | Y | . | . | Y | Y | Y | Y | . | Y | Y | Y | . | . | `0x3bcf` |
| 22 | Astrology | 50s | Y | Y | Y | Y | . | Y | Y | . | Y | Y | . | Y | . | . | Y | . | `0x4b6f` |
| 23 | Jihad | 60s | Y | . | Y | Y | . | . | Y | . | Y | Y | . | Y | Y | Y | Y | . | `0x7b4d` |
| 24 | Polytheism | 50s | Y | Y | Y | Y | Y | . | Y | Y | Y | Y | Y | Y | Y | Y | . | . | `0x3fdf` |
| 119 | Medicine | 50s | Y | Y | Y | Y | Y | . | Y | Y | Y | Y | . | Y | Y | Y | . | . | `0x3bdf` |
| 120 | Martyrdom | 100s | Y | . | Y | Y | . | . | Y | Y | Y | Y | . | Y | Y | Y | . | . | `0x3bcd` |

### Town Center

| ID | Tech | Time | Egy | Grk | Bab | Ass | Min | Hit | Pho | Sum | Per | Sha | Yam | Cho | Rom | Car | Pal | Mac | Mask |
|---:|---|---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|---:|
| 101 | Tool Age | 120s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 102 | Bronze Age | 140s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |
| 103 | Iron Age | 160s | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | Y | `0xffff` |

## `production.cpp` Audit Status

All `techs[]`, `trains[]`, and `builds[]` 16-civ masks match Rise of Rome `DATA2/EMPIRES.DAT` (0 discrepancies).
