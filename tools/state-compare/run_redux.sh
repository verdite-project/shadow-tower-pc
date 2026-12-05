#!/bin/bash
# Runs the retail game in PCSX-Redux (headless, silent) under state.lua.
# usage: run_redux.sh <out dir> <schedule> [frames] [full A:B]
# Environment: PCSX_REDUX_BIN, PCSX_REDUX_BIOS (default: the decomp's pinned build, see README.md),
#              ST_DISC_CUE (the retail disc's .cue), ST_TIMEOUT (seconds, default 1800),
#              ST_SPEED (PCSX-Redux's speed limit, default 1: real time),
#              ST_REDUX_AUDIO (1: record the sound output, below), ST_SPU_TRACE (1: spu_trace.lua)
#              ST_VRAM_EVERY (write the VRAM every Nth captured frame, tools/frame-compare)
#              ST_FE_VRAM_EVERY (write the VRAM every Nth front-end frame, frontend_compare.py)
#              ST_VRAM_FRAMES (write the VRAM at these schedule frames, frontend_compare.py)
set -u
here=$(cd "$(dirname "$0")" && pwd)
out=$1; schedule=$2; frames=${3:-0}; full=${4:-}
: "${PCSX_REDUX_BIN:=/nix/store/9y1x0b68hl6wl2iamjjz5y0fnpai90ra-pcsx-redux-6d083a39/bin/pcsx-redux}"
: "${PCSX_REDUX_BIOS:=/nix/store/p7c7axh3mddmg4akbizkyhaw2f6p1y2q-pcsx-redux-6d083a39-extracted/usr/share/pcsx-redux/resources/openbios.bin}"
: "${ST_DISC_CUE:=/mnt/e/roms/psx/Shadow Tower (USA).cue}"
rm -rf "$out"; mkdir -p "$out"
out=$(cd "$out" && pwd)
schedule=$(cd "$(dirname "$schedule")" && pwd)/$(basename "$schedule")
export ST_OUT="$out" ST_SCHEDULE="$schedule" ST_SC_DIR="$here" ST_FRAMES="$frames" ST_FULL="$full"
# tools/frame-compare: the VRAM every ST_VRAM_EVERY captured frames
if [ -n "${ST_VRAM_EVERY:-}" ]; then mkdir -p "$out/vram"; export ST_VRAM_EVERY ST_VRAM_AT="${ST_VRAM_AT:-}"; fi
# frontend_compare.py: the VRAM every ST_FE_VRAM_EVERY front-end frames
if [ -n "${ST_FE_VRAM_EVERY:-}" ]; then mkdir -p "$out/vram"; export ST_FE_VRAM_EVERY; fi
# and at the schedule frames ST_VRAM_FRAMES
if [ -n "${ST_VRAM_FRAMES:-}" ]; then mkdir -p "$out/vram"; export ST_VRAM_FRAMES; fi
# headless and silent: no display, the dummy SDL audio driver
# the memory card (README.md, "Save and load"): with ST_CARD (a raw 128 KiB image, kept outside the
# repo) the run starts from a copy of it under a home directory of its own, and leaves the card as the
# game wrote it in $out/home/.config/pcsx-redux/memcard1.mcd (card 2 stays out); without it
# PCSX-Redux's own cards are used
if [ -n "${ST_CARD:-}" ]; then
    mkdir -p "$out/home/.config/pcsx-redux"
    cp "$ST_CARD" "$out/home/.config/pcsx-redux/memcard1.mcd"
    export HOME="$out/home" XDG_CONFIG_HOME="$out/home/.config"
fi
export SDL_AUDIODRIVER=dummy
# ST_REDUX_AUDIO=1: PCSX-Redux's sound output into $out/sdlaudio.raw through SDL's disk driver (still
# silent; 32-bit float stereo at 44,100 Hz as PCSX-Redux sends it, paced by the host; docs/AUDIO.md).
# Never commit a dump.
if [ -n "${ST_REDUX_AUDIO:-}" ]; then
    export SDL_AUDIODRIVER=disk
fi
unset DISPLAY WAYLAND_DISPLAY
cd "$out"
start=$(date +%s)
timeout "${ST_TIMEOUT:-1800}" "$PCSX_REDUX_BIN" -run -bios "$PCSX_REDUX_BIOS" -iso "$ST_DISC_CUE" \
    -no-ui -safe -testmode -noupdate -softgpu -no-softgputhreaded -interpreter -debugger \
    -dofile "$here/state.lua" > "$out/stdout.log" 2>&1
code=$?
echo "exit=$code secs=$(( $(date +%s) - start ))" | tee -a "$out/drive.log"
