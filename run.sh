#!/bin/zsh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILD="$ROOT/build"
DLS="/System/Library/Components/CoreAudio.component/Contents/Resources/gs_instruments.dls"
SF2="/opt/homebrew/share/fluid-synth/sf2/VintageDreamsWaves-v2.sf2"
if [[ ! -x "$BUILD/empires" ]]; then
  echo "Build first: cmake -S \"$ROOT\" -B \"$BUILD\" && cmake --build \"$BUILD\" -j"
  exit 1
fi
if [[ -f "$DLS" ]]; then
  export SDL_SOUNDFONTS="$DLS"
elif [[ -f "$SF2" ]]; then
  export SDL_SOUNDFONTS="$SF2"
fi
export AOE_NATIVE_OVERLAY="${AOE_NATIVE_OVERLAY:-$ROOT/assets}"
cd "$ROOT"
exec "$BUILD/empires" "$@"
