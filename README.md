# shadow-tower-pc (working name)

A native PC port of **Shadow Tower** (PS1, SLUS-00863), built from the matching decompilation at [verdite-project/shadow-tower-decomp](https://github.com/verdite-project/shadow-tower-decomp) (included as the `decomp` submodule).

No game data is included. You need your own copy of the game disc.

## Goals

- The decomp's C compiled natively as a 64-bit program, with no emulation of PS1 hardware.
- A native renderer driven by the game itself, not by emulating the PS1 GPU: high resolution, widescreen, longer draw distance, and high frame rates with interpolation over the game's 20 Hz logic.
- Modern behaviour on by default, with a switch back to the original look where it matters.
- Windows and Linux.

## Plan

| Milestone | Scope | Gate |
|---|---|---|
| M0 | Native 64-bit build of ST and the 36 map overlays; C geometry (GTE) math; SDK replacements (CD, pad, memory card, timing) | Boots headless; per-frame game state matches the PCSX-Redux reference runs |
| M1 | Temporary reference renderer (walks the original ordering table at 1x); sound; STR movies | Playable; screen-by-screen comparison against the original. Deleted after M2 |
| M2 | Native renderer driven by the game: world, models, then 2D/HUD/menus/fades; widescreen, draw distance, interpolation | Nothing draws through the M1 path |

Versus mode (VS.EXE) comes after the main game.

## Status

M0 in progress: ST.EXE and the 36 map overlays build as one native 64-bit program (Windows and Linux) that boots headless into the main loop. See [docs/BUILDING.md](docs/BUILDING.md) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
