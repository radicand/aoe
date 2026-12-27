#!/usr/bin/env python3
"""Deterministic Age of Empires: The Rise of Rome (1998) tech-tree extractor & validator.

Parses retail AOEX DATA2/EMPIRES.DAT (VER 3.7, 16 civilizations, 127 techs) using
the exact binary structures from aoe1-decomp (RGE_Effects, TRIBE_Master_Player,
TRIBE_Tech), generates doc/tech_tree.md with visual Mermaid diagrams and per-civ
availability tables + civ bonuses, and audits game/src/world/production.cpp.
"""

from __future__ import annotations

import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_DAT = Path("/Users/nickpappas/Downloads/AOEX/GAME/DATA2/EMPIRES.DAT")
PROD_CPP = ROOT / "game/src/world/production.cpp"
OUT_MD = ROOT / "doc/tech_tree.md"

CIVS = [
    ("Egyptian", "Egy", "Egyptian"),
    ("Greek", "Grk", "Greek"),
    ("Babylonian", "Bab", "Babylonian"),
    ("Assyrian", "Ass", "Assyrian"),
    ("Minoan", "Min", "Minoan"),
    ("Hittite", "Hit", "Hittite"),
    ("Phoenician", "Pho", "Phoenician"),
    ("Sumerian", "Sum", "Sumerian"),
    ("Persian", "Per", "Persian"),
    ("Shang", "Sha", "Shang"),
    ("Yamato", "Yam", "Yamato"),
    ("Choson", "Cho", "Choson"),
    ("Roman", "Rom", "Roman"),
    ("Carthaginian", "Car", "Carthage"),
    ("Palmyran", "Pal", "Palmyra"),
    ("Macedonian", "Mac", "Macedonian"),
]

CIV_BONUSES = [
    "Chariot/Chariot Archer +33% HP; Priests +3 range/LOS; Gold Miners +20% gather",
    "Academy units +30% speed; Warships +30% speed",
    "Walls & Towers 2x HP; Stone Miners +20% gather; Priests recharge faster",
    "Villagers +30% speed; Archers fire ~25% faster",
    "Ships -30% cost; Composite Bowman +2 range/LOS; Farms +60 food",
    "Stone Thrower/Catapult line 2x HP; Archers +1 attack; Warships +4 range/LOS",
    "Elephants -25% cost; Woodcutters +30% gather",
    "Villagers +15 HP (40); Farms +250 food (2x); Catapults fire ~30% faster",
    "Elephants +50% speed; Hunters +30% gather; Farms -75 food",
    "Villagers cost 35 food (-30%); Walls 2x HP",
    "Cavalry/Chariot/Scout/Horse Archer -25% cost; Ships +30% HP; Villagers +30% speed",
    "Long Swordsman & Legion +80 HP; Towers +2 range/LOS; Priests -30% cost",
    "Buildings -15% cost (not Wonders); Towers -50% cost; Swordsmen attack +20% faster",
    "Elephants & Academy units +25% HP; Transports +30% speed; Fire Galley +25% attack",
    "Villagers cost 75 food, work +20% faster, +1 armor; Camel Riders +25% speed; Free Tribute",
    "Siege Workshop units -50% cost; Non-Priest units +2 LOS; Academy +2 pierce armor; 4x conversion resist",
]

BUILDING_NAMES = {
    -1: "Auto / Passive",
    0: "Academy",
    12: "Barracks",
    45: "Dock",
    49: "Siege Workshop",
    68: "Granary",
    82: "Government Center",
    84: "Market",
    87: "Archery Range",
    101: "Stable",
    103: "Storage Pit",
    104: "Temple",
    109: "Town Center",
}


def load_empires_dat(path: Path) -> bytes:
    raw = path.read_bytes()
    data = zlib.decompress(raw, -15)
    assert data[:8] == b"VER 3.7\x00", f"Unexpected header: {data[:8]!r}"
    return data


def parse_civ_effects(data: bytes) -> tuple[list[tuple[str, int]], list[tuple[int, str, list]]]:
    gaia_pos = data.find(b"\x01Gaia\x00", 100000)
    assert gaia_pos > 0, "Could not locate Gaia master player"
    effects_end = gaia_pos - 2

    effects = None
    for start in range(100000, effects_end - 4):
        n = struct.unpack_from("<i", data, start)[0]
        if not (50 <= n <= 600):
            continue
        off = start + 4
        ok = True
        effs = []
        for i in range(n):
            if off + 33 > effects_end:
                ok = False
                break
            name = data[off : off + 31].split(b"\x00")[0].decode("latin1", "replace")
            off += 31
            nc = struct.unpack_from("<h", data, off)[0]
            off += 2
            if nc < 0 or nc > 400 or off + nc * 11 > effects_end:
                ok = False
                break
            cmds = [struct.unpack_from("<Bhhhf", data, off + j * 11) for j in range(nc)]
            off += nc * 11
            effs.append((i, name, cmds))
        if ok and off == effects_end:
            effects = effs
            break
    assert effects is not None, "Could not parse RGE_Effects table"

    civ_tt: list[tuple[str, int]] = []
    for cname, _, dat_name in CIVS:
        pat = b"\x01" + dat_name.encode("ascii") + b"\x00"
        pos = data.find(pat, gaia_pos)
        assert pos > 0, f"Could not locate civ {cname} ({dat_name})"
        _, tt_id = struct.unpack_from("<hh", data, pos + 21)
        civ_tt.append((cname, tt_id))

    return civ_tt, effects


def parse_tribe_tech(data: bytes) -> list[dict]:
    tech_start = None
    for start in range(len(data) - 30000, len(data) - 10):
        n = struct.unpack_from("<h", data, start)[0]
        if not (100 <= n <= 250):
            continue
        off = start + 2
        ok = True
        for _ in range(n):
            if off + 54 > len(data):
                ok = False
                break
            off += 52
            nlen = struct.unpack_from("<h", data, off)[0]
            off += 2
            if nlen < 0 or nlen > 100 or off + nlen > len(data):
                ok = False
                break
            off += nlen
        if ok and off == len(data):
            tech_start = start
            break
    assert tech_start is not None, "Could not locate TRIBE_Tech table"

    off = tech_start
    n = struct.unpack_from("<h", data, off)[0]
    off += 2
    techs = []
    for i in range(n):
        prereqs = list(struct.unpack_from("<4h", data, off))
        off += 8
        costs = []
        for _ in range(3):
            attr, cost, used = struct.unpack_from("<hhB", data, off)
            off += 5
            costs.append((attr, cost, used))
        req, bld, s1, s2, rtime, eff_id, track, icon, bloc, h1, h2, hk = struct.unpack_from(
            "<8hB3i", data, off
        )
        off += 29
        nlen = struct.unpack_from("<h", data, off)[0]
        off += 2
        name = data[off : off + nlen].split(b"\x00")[0].decode("latin1", "replace")
        off += nlen
        techs.append(
            {
                "id": i,
                "name": name,
                "prereqs": prereqs,
                "costs": costs,
                "req": req,
                "bld": bld,
                "rtime": rtime,
                "effect": eff_id,
                "icon": icon,
            }
        )
    return techs


def compute_effective_masks(
    techs: list[dict], civ_tt: list[tuple[str, int]], effects: list[tuple[int, str, list]]
) -> tuple[dict[int, int], dict[int, int]]:
    ncivs = len(civ_tt)
    direct_disabled: list[set[int]] = []
    for _, eid in civ_tt:
        _, _, cmds = effects[eid]
        direct_disabled.append({int(amt) for c, a, b, d, amt in cmds if c == 102})

    direct_mask: dict[int, int] = {}
    effective_mask: dict[int, int] = {}

    for t in techs:
        tid = t["id"]
        dm = 0
        for ci in range(ncivs):
            if tid not in direct_disabled[ci]:
                dm |= 1 << ci
        direct_mask[tid] = dm

    for ci in range(ncivs):
        reachable = {t["id"] for t in techs if t["id"] not in direct_disabled[ci]}
        changed = True
        while changed:
            changed = False
            for tid in list(reachable):
                t = techs[tid]
                prereqs = [p for p in t["prereqs"] if p >= 0]
                if not prereqs:
                    continue
                need = t["req"] if t["req"] > 0 else len(prereqs)
                have = sum(1 for p in prereqs if p in reachable)
                if have < need:
                    reachable.remove(tid)
                    changed = True
        for tid in reachable:
            effective_mask[tid] = effective_mask.get(tid, 0) | (1 << ci)
    for t in techs:
        effective_mask.setdefault(t["id"], 0)
    return direct_mask, effective_mask


def audit_production_cpp(
    techs: list[dict], direct_mask: dict[int, int], effective_mask: dict[int, int]
) -> list[str]:
    src = PROD_CPP.read_text()
    issues: list[str] = []

    for m in re.finditer(
        r'\{(\d+),\s*"([^"]+)",\s*([^,]+),\s*(\d+),\s*Resources\(([^)]*)\),\s*(\d+),\s*(civ_all|0x[0-9a-fA-F]+),\s*\{([^}]+)\},\s*(\d+),\s*(true|false),\s*(\d+)\}',
        src,
    ):
        tid = int(m.group(1))
        name = m.group(2)
        pmask = 0xFFFF if m.group(7) == "civ_all" else int(m.group(7), 16)
        em = effective_mask[tid]
        if pmask != em:
            issues.append(
                f"techs[{tid}] ({name}): production.cpp mask=0x{pmask:04x} != RoR EMPIRES.DAT effective=0x{em:04x}"
            )

    for m in re.finditer(
        r"\{EntityType::(\w+),\s*EntityType::(\w+),\s*(-?\d+),\s*(\d+),\s*(civ_all|0x[0-9a-fA-F]+)\}",
        src,
    ):
        unit, bld = m.group(1), m.group(2)
        tid = int(m.group(3))
        pmask = 0xFFFF if m.group(5) == "civ_all" else int(m.group(5), 16)
        if tid >= 0:
            em = effective_mask[tid]
            if pmask != em:
                issues.append(
                    f"trains[{unit} @ {bld}] (tech {tid}): production.cpp mask=0x{pmask:04x} != RoR EMPIRES.DAT effective=0x{em:04x}"
                )

    for m in re.finditer(
        r"\{EntityType::(\w+),\s*(-?\d+),\s*(\d+),\s*(civ_all|0x[0-9a-fA-F]+),\s*EntityType::(\w+)\}",
        src,
    ):
        bld = m.group(1)
        tid = int(m.group(2))
        pmask = 0xFFFF if m.group(4) == "civ_all" else int(m.group(4), 16)
        if tid >= 0:
            em = effective_mask[tid]
            if pmask != em:
                issues.append(
                    f"builds[{bld}] (tech {tid}): production.cpp mask=0x{pmask:04x} != RoR EMPIRES.DAT effective=0x{em:04x}"
                )
    return issues


def generate_markdown(
    techs: list[dict], effective_mask: dict[int, int], issues: list[str]
) -> str:
    lines: list[str] = []
    lines.append("# Age of Empires: The Rise of Rome (1998) — Civilization Tech Tree & Bonuses")
    lines.append("")
    lines.append(
        "Generated deterministically from retail `AOEX/GAME/DATA2/EMPIRES.DAT` (VER 3.7, 16 civilizations, 127 techs) via `tools/extract_tech_tree.py`."
    )
    lines.append("")
    lines.append("## Civilizations & Base Bonuses (IDs `0..15`)")
    lines.append("")
    lines.append("| ID | Bit | Civilization | Short | Base Bonuses |")
    lines.append("|---:|---:|---|---|---|")
    for ci, (cname, short, _) in enumerate(CIVS):
        lines.append(f"| {ci} | `0x{1 << ci:04x}` | {cname} | `{short}` | {CIV_BONUSES[ci]} |")
    lines.append("")

    lines.append("## Visual Tech Trees (Rise of Rome)")
    lines.append("")
    lines.append("### Military & Siege Lines")
    lines.append("```mermaid")
    lines.append("flowchart LR")
    lines.append("  subgraph Barracks")
    lines.append("    Clubman --> Axeman --> ShortSword[\"Short Swordsman\"] --> BroadSword[\"Broad Swordsman\"] --> LongSword[\"Long Swordsman\"] --> Legion")
    lines.append("    Slinger[\"Slinger (Tool)\"]")
    lines.append("  end")
    lines.append("  subgraph Archery[\"Archery Range\"]")
    lines.append("    Bowman --> ImpBow[\"Improved Bowman\"] --> CompBow[\"Composite Bowman\"]")
    lines.append("    ChariotArch[\"Chariot Archer (Wheel)\"]")
    lines.append("    HorseArch[\"Horse Archer\"] --> HeavyHorseArch[\"Heavy Horse Archer\"]")
    lines.append("    EleArch[\"Elephant Archer\"]")
    lines.append("  end")
    lines.append("  subgraph Stable")
    lines.append("    Scout")
    lines.append("    Chariot[\"Chariot (Wheel)\"] --> Scythe[\"Scythe Chariot (Iron)\"]")
    lines.append("    Camel[\"Camel Rider (Bronze)\"]")
    lines.append("    Cavalry --> HeavyCav[\"Heavy Cavalry\"] --> Cataphract")
    lines.append("    WarEle[\"War Elephant\"] --> ArmEle[\"Armored Elephant (Iron)\"]")
    lines.append("  end")
    lines.append("  subgraph Academy")
    lines.append("    Hoplite --> Phalanx --> Centurion")
    lines.append("  end")
    lines.append("  subgraph Siege[\"Siege Workshop\"]")
    lines.append("    StoneThrower[\"Stone Thrower\"] --> Catapult --> HeavyCatapult[\"Heavy Catapult\"]")
    lines.append("    Ballista --> Helepolis")
    lines.append("  end")
    lines.append("```")
    lines.append("")
    lines.append("### Naval & Fortification Lines")
    lines.append("```mermaid")
    lines.append("flowchart LR")
    lines.append("  subgraph Dock")
    lines.append("    ScoutShip[\"Scout Ship (Tool)\"] --> WarGalley[\"War Galley (Bronze)\"] --> Trireme[\"Trireme (Iron)\"]")
    lines.append("    FireGalley[\"Fire Galley (Iron)\"]")
    lines.append("    LightTrans[\"Light Transport (Tool)\"]")
    lines.append("    FishShip[\"Fishing Ship (Bronze)\"]")
    lines.append("    TradeShip[\"Merchant Ship (Bronze)\"]")
    lines.append("  end")
    lines.append("  subgraph Granary")
    lines.append("    SmallWall[\"Small Wall (Tool)\"] --> MedWall[\"Medium Wall (Bronze)\"] --> FortWall[\"Fortified Wall (Iron)\"]")
    lines.append("    WatchTower[\"Watch Tower (Tool)\"] --> SentryTower[\"Sentry Tower (Bronze)\"] --> GuardTower[\"Guard Tower (Iron)\"] --> BallistaTower[\"Ballista Tower (Iron)\"]")
    lines.append("  end")
    lines.append("```")
    lines.append("")

    lines.append("## Per-Civilization Availability Matrix (16 Civs, Transitive Closure)")
    lines.append("")
    lines.append("`Y` = available, `.` = unavailable.")
    lines.append("")

    by_bld: dict[str, list[dict]] = {}
    for t in techs:
        if t["name"].startswith("shadow"):
            continue
        if t["bld"] < 0 and t["id"] not in (118, 123, 124):
            continue
        bname = BUILDING_NAMES.get(t["bld"], f"Building {t['bld']}")
        if t["id"] == 118:
            bname = "Dock"
        elif t["id"] == 123:
            bname = "Barracks"
        elif t["id"] == 124:
            bname = "Stable"
        by_bld.setdefault(bname, []).append(t)

    header = "| ID | Tech | Time | " + " | ".join(s for _, s, _ in CIVS) + " | Mask |"
    sep = "|---:|---|---:|" + ":---:|" * len(CIVS) + "---:|"

    for bname in sorted(by_bld.keys()):
        lines.append(f"### {bname}")
        lines.append("")
        lines.append(header)
        lines.append(sep)
        for t in sorted(by_bld[bname], key=lambda x: x["id"]):
            em = effective_mask[t["id"]]
            cols = ["Y" if (em & (1 << ci)) else "." for ci in range(len(CIVS))]
            lines.append(
                f"| {t['id']} | {t['name']} | {t['rtime']}s | "
                + " | ".join(cols)
                + f" | `0x{em:04x}` |"
            )
        lines.append("")

    lines.append("## `production.cpp` Audit Status")
    lines.append("")
    if not issues:
        lines.append("All `techs[]`, `trains[]`, and `builds[]` 16-civ masks match Rise of Rome `DATA2/EMPIRES.DAT` (0 discrepancies).")
    else:
        for iss in issues:
            lines.append(f"- {iss}")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    args = [a for a in sys.argv[1:] if not a.startswith("-")]
    dat_path = Path(args[0]) if args else DEFAULT_DAT
    data = load_empires_dat(dat_path)
    civ_tt, effects = parse_civ_effects(data)
    techs = parse_tribe_tech(data)
    direct_mask, effective_mask = compute_effective_masks(techs, civ_tt, effects)
    if "--dump-masks" in sys.argv:
        for t in techs:
            print(f"{t['id']:3d} 0x{effective_mask[t['id']]:04x} {t['name']}")
        return 0
    issues = audit_production_cpp(techs, direct_mask, effective_mask)
    OUT_MD.write_text(generate_markdown(techs, effective_mask, issues))
    print(f"Wrote {OUT_MD} ({len(techs)} techs, 16 civs, {len(issues)} audit issues)")
    for iss in issues[:20]:
        print("  ISSUE:", iss)
    if len(issues) > 20:
        print(f"  ... and {len(issues) - 20} more")
    return 1 if ("--check" in sys.argv and issues) else 0


if __name__ == "__main__":
    raise SystemExit(main())
