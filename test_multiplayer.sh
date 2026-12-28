#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"

if [ ! -x "$ROOT/build/empires" ]; then
    echo "Building empires first..."
    ./build.sh
fi

exec python3 "$ROOT/tests/multiplayer_suite.py" "$@"
