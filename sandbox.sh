#!/bin/zsh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
OUT="$ROOT/build/sandbox.out"

cmds=(
  start "wait 500" check "assert building town_center" "expect assert building barracks" "assert unit villager" "assert res food 200" "assert res wood 200" "assert res gold 0" "assert res stone 150"
  "overlap house" "waterplace house"
  "expect research 101" "assert age 1" "assert notech 101"
  "expect research 64" "assert notech 64"
  seed "assert res wood 100000" "assert res food 100000" "assert res gold 100000" "assert res stone 100000"
  "cheats off" "chat woodstock" "wait 300" "assert res wood 100000"
  cheats "chat woodstock" "chat coinage" "chat quarry" "chat pepperoni pizza" "wait 300"
  "assert res wood 101000"
  "chat steroids" "chat reveal map" "chat no fog" "wait 300"
  "train villager" "waitdone 60000" "expect train villager" "assert pop"
  movewater "watch 25000" check
  movetc "watch 40000" check
)

for _ in {1..10}; do
  cmds+=("place house" "waitdone 60000")
done

cmds+=(
  "place granary" "waitdone 60000" "place storage_pit" "waitdone 60000" "place dock" "waitdone 60000" "place barracks" "waitdone 60000"
  "research 101" "waitdone 5000" "assert age 2" "assert tech 101"
  "place market" "waitdone 60000" "place archery_range" "waitdone 60000" "place stable" "waitdone 60000"
  "place farm" "waitdone 60000" "place wall" "waitdone 60000"
  "research 16" "waitdone 4000" "assert tech 16" "place watch_tower" "waitdone 60000"
  "research 11" "waitdone 4000" "assert tech 11" "place stone_wall" "waitdone 60000"
)

# Tool Age researches available once the matching building exists.
for tech in 40 41 42 46 63 81 107 108 109; do
  cmds+=("research $tech" "waitdone 4000" "assert tech $tech")
done

cmds+=(
  "research 102" "waitdone 5000" "assert age 3" "assert tech 102"
  "place academy" "waitdone 60000" "place siege_workshop" "waitdone 60000"
  "place temple" "waitdone 60000" "place government_center" "waitdone 60000"
  "research 12" "waitdone 4000" "place sentry_tower" "waitdone 60000"
  "research 13" "waitdone 4000"
)

for tech in 4 5 6 21 22 24 28 31 32 34 43 44 45 47 51 56 57 64 112 114; do
  cmds+=("research $tech" "waitdone 4000" "assert tech $tech")
done
cmds+=("research 65" "waitdone 4000" "assert tech 65")

cmds+=("research 103" "waitdone 5000" "assert age 4" "assert tech 103")

for tech in 7 8 9 15 18 19 20 23; do
  cmds+=("research $tech" "waitdone 4000" "assert tech $tech")
done
cmds+=("research 30" "waitdone 4000" "assert tech 30")
for tech in 35 37 48 49 50 52; do
  cmds+=("research $tech" "waitdone 4000" "assert tech $tech")
done
cmds+=("research 66" "waitdone 4000" "assert tech 66")
for tech in 80 106 110; do
  cmds+=("research $tech" "waitdone 4000" "assert tech $tech")
done
cmds+=("research 111" "waitdone 4000" "assert tech 111")
cmds+=("research 113" "waitdone 4000" "assert tech 113")
cmds+=("research 117" "waitdone 4000" "assert tech 117")
for tech in 2 25; do
  cmds+=("research $tech" "waitdone 4000" "assert tech $tech")
done

cmds+=("place guard_tower" "waitdone 60000" "place ballista_tower" "waitdone 60000" "place fortified_wall" "waitdone 60000" "place wonder" "waitdone 60000")

units=(villager clubman axeman short_swordsman bowman improved_bowman composite_bowman chariot_archer elephant_archer scout chariot war_elephant hoplite stone_thrower priest fishing_ship trade_ship transport scout_ship war_galley trireme)
for unit in $units; do
  cmds+=("train $unit" "waitdone 60000" "assert unit $unit")
done

cmds+=(check "assert pop" state "shot sandbox.ppm")

"$ROOT/playtest.sh" "${cmds[@]}" | tee "$OUT"
echo "sandbox ok"
