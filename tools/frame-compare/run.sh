#!/bin/bash
# The port's picture against the retail game's: runs a state-compare case with both sides writing the
# whole VRAM every N captured frames, then compare_vram.py (README.md).
#
# usage: run.sh <schedule name> <frames> [every] [--port-only]
#   schedule name, frames: as tools/state-compare/run_case.sh
#   every:       VRAM every Nth captured frame (default 10)
#   --port-only: reuse the last PCSX-Redux run (it must have been made with the same `every`)
#
# The dumps go to tools/state-compare/runs/{r,p}_<name>/vram (ignored by git: never commit them),
# the report to runs/frame_<name>.txt, the worst frames' pictures to runs/frame_<name>/.
# Environment: as run_case.sh (ST_STATES, ST_CARD, ST_DISC, ST_PORT, ...); PYTHON with numpy and Pillow.
set -u
here=$(cd "$(dirname "$0")" && pwd)
sc=$here/../state-compare
name=$1; frames=$2; every=${3:-10}; mode=${4:-}
[ "$every" = "--port-only" ] && { mode=--port-only; every=10; }
py=${PYTHON:-}
if [ -z "$py" ]; then
    for c in python3 python; do "$c" -c 'import numpy' 2>/dev/null && { py=$c; break; }; done
fi
[ -n "$py" ] || { echo "frame-compare needs a Python 3 with numpy (PYTHON=...)"; exit 1; }

ST_VRAM_EVERY=$every "$sc/run_case.sh" "$name" "$frames" $mode | tail -3
"$py" "$here/compare_vram.py" "$sc/runs/r_$name/vram" "$sc/runs/p_$name/vram" \
    --diff-dir "$sc/runs/frame_$name" --json "$sc/runs/frame_$name.json" > "$sc/runs/frame_$name.txt"
sed -n '/^TOTAL/,$p' "$sc/runs/frame_$name.txt"
