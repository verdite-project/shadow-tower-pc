#!/bin/bash
# Route planning: runs a plan in PCSX-Redux under planner.lua (headless, silent, no debugger,
# no speed limit), then turns its screenshots into PNGs. README.md, "Planning a schedule".
# usage: run_plan.sh <out dir> <plan>      (Linux; from Windows through wsl.exe -d Decomp)
# Environment: as run_redux.sh; ST_EVERY (planner.lua); ST_DEBUG=1 adds -debugger (the plan's bp steps)
set -u
here=$(cd "$(dirname "$0")" && pwd)
out=$1; plan=$2
: "${PCSX_REDUX_BIN:=/nix/store/9y1x0b68hl6wl2iamjjz5y0fnpai90ra-pcsx-redux-6d083a39/bin/pcsx-redux}"
: "${PCSX_REDUX_BIOS:=/nix/store/p7c7axh3mddmg4akbizkyhaw2f6p1y2q-pcsx-redux-6d083a39-extracted/usr/share/pcsx-redux/resources/openbios.bin}"
: "${ST_DISC_CUE:=/mnt/e/roms/psx/Shadow Tower (USA).cue}"
rm -rf "$out"; mkdir -p "$out"
out=$(cd "$out" && pwd)
plan=$(cd "$(dirname "$plan")" && pwd)/$(basename "$plan")
export ST_OUT="$out" ST_PLAN="$plan"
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
unset DISPLAY WAYLAND_DISPLAY
cd "$out"
start=$(date +%s)
timeout "${ST_TIMEOUT:-1800}" "$PCSX_REDUX_BIN" -run -bios "$PCSX_REDUX_BIOS" -iso "$ST_DISC_CUE" \
    -no-ui -safe -testmode -noupdate -softgpu -no-softgputhreaded -interpreter \
    $([ "${ST_DEBUG:-0}" = 1 ] && echo -debugger) -dofile "$here/planner.lua" > "$out/stdout.log" 2>&1
echo "exit=$? secs=$(( $(date +%s) - start ))" | tee -a "$out/plan.log"
