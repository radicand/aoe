#!/bin/zsh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILD="$ROOT/build"
SF2="/opt/homebrew/share/fluid-synth/sf2/VintageDreamsWaves-v2.sf2"

if [[ ! -x "$BUILD/empires" ]]; then
  echo "Build first: ./build.sh" >&2
  exit 1
fi

if [[ -n "${AOE_PLAYTEST_DIR:-}" ]]; then
  DIR="$AOE_PLAYTEST_DIR"
  rm -rf "$DIR"
  mkdir -p "$DIR"
else
  PREFIX="${AOE_TEST_NAME:+playtest-${AOE_TEST_NAME}-}"
  DIR="$(mktemp -d "$BUILD/${PREFIX:-playtest-}XXXXXX")"
fi
if [[ -z "${AOE_NO_LATEST_LINK:-}" ]]; then
  ln -sfn "$DIR" "$BUILD/playtest-latest"
fi
echo "PLAYTEST_DIR=$DIR"

export AOE_PLAYTEST_DIR="$DIR"
export SDL_AUDIO_DRIVER=dummy
unset SDL_SOUNDFONTS

cd "$BUILD"
./empires >"$DIR/game.log" 2>&1 &
pid=$!

cleanup() {
  if kill -0 "$pid" 2>/dev/null; then
    printf 'quit\n' >"$DIR/cmd.tmp"
    mv "$DIR/cmd.tmp" "$DIR/cmd"
    for _ in {1..20}; do
      kill -0 "$pid" 2>/dev/null || break
      sleep 0.1
    done
    if kill -0 "$pid" 2>/dev/null; then
      kill "$pid" 2>/dev/null || true
      for _ in {1..10}; do
        kill -0 "$pid" 2>/dev/null || break
        sleep 0.1
      done
      kill -9 "$pid" 2>/dev/null || true
    fi
  fi
}
trap cleanup EXIT

fail() {
  echo "$1" >&2
  if [[ -f "$DIR/game.log" ]]; then
    echo "--- game.log ---" >&2
    tail -n 40 "$DIR/game.log" >&2
  fi
  exit 1
}

for _ in {1..100}; do
  [[ -f "$DIR/ready" ]] && break
  if ! kill -0 "$pid" 2>/dev/null; then
    fail "empires exited before playtest ready"
  fi
  sleep 0.1
done
[[ -f "$DIR/ready" ]] || fail "playtest did not become ready"

send() {
  local line="$1"
  rm -f "$DIR/ack"
  printf '%s\n' "$line" >"$DIR/cmd.tmp"
  mv "$DIR/cmd.tmp" "$DIR/cmd"
  local i
  for i in {1..24000}; do
    if [[ -f "$DIR/ack" ]]; then
      cat "$DIR/ack"
      return 0
    fi
    if ! kill -0 "$pid" 2>/dev/null; then
      fail "empires exited during: $line"
    fi
    if (( i < 20 )); then
      sleep 0.005
    else
      sleep 0.02
    fi
  done
  fail "timeout waiting for: $line"
}

convert_shots() {
  local ppm png
  for ppm in "$DIR"/*.ppm(N); do
    png="${ppm%.ppm}.png"
    if command -v sips >/dev/null; then
      sips -s format png "$ppm" --out "$png" >/dev/null
    fi
  done
}

run_line() {
  local line="$1"
  local expect=0
  local ack
  if [[ "$line" == expect\ * ]]; then
    expect=1
    line="${line#expect }"
  fi
  if [[ "$line" == until\ * ]]; then
    # retry for a while, for things that take time
    line="${line#until }"
    local try
    for try in {1..60}; do
      ack="$(send "$line")"
      [[ "$ack" == error* ]] || break
      sleep 0.25
    done
  else
    ack="$(send "$line")"
  fi
  if (( expect )); then
    if [[ "$ack" == error* ]]; then
      printf 'ok expect %s\n' "$ack"
      return 0
    fi
    printf 'error expect %s -> %s\n' "$line" "$ack"
    fail "playtest failed: expect $line -> $ack"
  fi
  printf '%s\n' "$ack"
  if [[ "$ack" == error* ]]; then
    send state >/dev/null || true
    fail "playtest failed: $line -> $ack"
  fi
  if [[ "$line" == shot* ]]; then
    convert_shots
  fi
}

if [[ $# -gt 0 ]]; then
  for line in "$@"; do
    run_line "$line"
  done
else
  while IFS= read -r line; do
    [[ -z "$line" || "$line" == \#* ]] && continue
    run_line "$line"
  done
fi

send quit >/dev/null
wait "$pid" || true
trap - EXIT
