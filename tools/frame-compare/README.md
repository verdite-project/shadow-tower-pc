# Frame comparison with the retail game (M1)

The check of the M1 reference renderer (`port/gpu`, temporary; `docs/RENDERER_ORACLE.md`): the
port's VRAM against the retail game's in PCSX-Redux at the same frames of the same schedule.

It rides on the state comparison (`tools/state-compare/README.md`): the same schedules, the same
timing replay and input, the same captured main-loop frames. With `ST_VRAM_EVERY=N`, `state.lua`
writes `PCSX.GPU.getVRAM()` and the port (`--vram-out`, comparison build only) its own VRAM at every
Nth captured frame, both as raw 1 MiB files. The game state must match first: a frame whose state
differs cannot be expected to draw the same.

Nothing here holds game data; the dumps are written under `tools/state-compare/runs/`, which git
ignores. Never commit them.

## Running

```sh
ST_STATES=/mnt/c/.../states tools/frame-compare/run.sh s_main 228 10
tools/frame-compare/run.sh s_main 228 10 --port-only     # reuse the PCSX-Redux run
```

`run.sh` runs `run_case.sh` with `ST_VRAM_EVERY`, then `compare_vram.py`, which writes
`runs/frame_<name>.txt` (one line per dumped frame, then a total), `runs/frame_<name>.json`, and for
the worst frames `runs/frame_<name>/diff_NNNNNN.png` (retail, port, and a map of the differing
pixels) and `vram_NNNNNN.png` (both whole VRAMs). It needs a Python with numpy and Pillow.

Environment, besides `run_case.sh`'s (`ST_STATES`, `ST_SPEED=16` for speed, ...):

- `ST_VRAM_AT=vblank`: both sides dump at the vblank after the captured frame. Use it: in
  menu loops PCSX-Redux has not finished drawing at the capture point. A fresh PCSX-Redux run is
  needed when this changes.
- `ST_GPU_REDUX=1` (port only): follow PCSX-Redux's soft GPU where it differs from the hardware.
  It does not dither flat texture-blended primitives. This isolates real differences;
  `docs/RENDERER_ORACLE.md` lists them.

`compare_vram.py <retail dir> <port dir>` can also be run by itself; `--fb-width 640` for a
640-wide screen.

## What is compared

- **Frame buffers**: x 0..319, y 0..479, the two draw buffers (the game draws to one while the other
  is shown). Each differing pixel is put in a class: `mask` (only bit 15), `off-by-1` (every 5-bit
  channel within 1), `near` (within 3) and `far`.
- **The rest of VRAM**: textures and CLUTs, uploaded by the game (`LoadImage`, `MoveImage`); any
  difference there is a difference in what the game uploaded, not in drawing.

PCSX-Redux's software GPU is the reference here, not the PS1's hardware: where the two differ,
the port follows the hardware as psx-spx documents it, and the difference is listed in
`docs/RENDERER_ORACLE.md`.
