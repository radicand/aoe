#!/bin/zsh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"

NCPU="$(sysctl -n hw.ncpu 2>/dev/null || echo 4)"
DEFAULT_JOBS=$(( NCPU > 6 ? 6 : NCPU ))
JOBS="${AOE_TEST_JOBS:-$DEFAULT_JOBS}"
(( JOBS < 1 )) && JOBS=1

exec python3 - "$ROOT" "$JOBS" <<'PY'
import concurrent.futures
import glob
import os
import subprocess
import sys
import time

root = sys.argv[1]
jobs = int(sys.argv[2])
scripts = sorted(glob.glob(os.path.join(root, "tests", "*.txt")))
total = len(scripts)
t0 = time.monotonic()
print(f"Running {total} playtest scripts (jobs={jobs})...", flush=True)

def run_one(script):
    name = os.path.basename(script)
    env = os.environ.copy()
    env["AOE_NO_LATEST_LINK"] = "1"
    env["AOE_TEST_NAME"] = os.path.splitext(name)[0]
    st = time.monotonic()
    with open(script, "rb") as f:
        proc = subprocess.run(
            [os.path.join(root, "playtest.sh")],
            stdin=f,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            env=env,
        )
    elapsed = time.monotonic() - st
    return name, proc.returncode, elapsed, proc.stdout.decode("utf-8", "replace")

passed = 0
failed = 0
with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
    futs = [ex.submit(run_one, s) for s in scripts]
    for fut in concurrent.futures.as_completed(futs):
        name, rc, elapsed, out = fut.result()
        if rc == 0:
            passed += 1
            print(f"PASS {name} ({elapsed:.1f}s)", flush=True)
        else:
            failed += 1
            print(f"FAIL {name} ({elapsed:.1f}s)", file=sys.stderr, flush=True)
            print(out, file=sys.stderr, flush=True)

total_elapsed = time.monotonic() - t0
print(f"Summary: {passed}/{total} passed in {total_elapsed:.1f}s", flush=True)
sys.exit(1 if failed else 0)
PY
