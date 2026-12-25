#!/bin/zsh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
fail=0
for script in "$ROOT"/tests/*.txt; do
  name="$(basename "$script")"
  echo "== $name"
  if ! "$ROOT/playtest.sh" <"$script"; then
    echo "FAIL $name" >&2
    fail=1
    break
  fi
  echo "PASS $name"
done
exit "$fail"
