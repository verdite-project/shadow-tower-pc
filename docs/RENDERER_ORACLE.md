# The M1 reference renderer ("oracle") (TEMPORARY)

> **Temporary.** `port/gpu/` is a software model of the PS1 GPU, drawn at 1x into a
> 1024x512 VRAM. It makes M1 playable and gives a picture the retail game can be checked
> against, pixel for pixel. It is deleted once the M2 game-level renderer draws everything
> (no hybrid stays in play). Nothing new may depend on it. Deletion steps:
> [port/gpu/README.md](../port/gpu/README.md).

## Design

LIBGPU (`port/sdk/gpu.c`) keeps its M0 interface and passes the work to `port/gpu`:

| LIBGPU | oracle |
| --- | --- |
| `LoadImage`, `StoreImage`, `MoveImage` | `gpu_load_image`, `gpu_store_image`, `gpu_move_image` (wrap at the VRAM edges, honour the mask bits; MoveImage copies a row at a time, bottom-up when the destination is below the source) |
| `ClearImage`, `ClearImage2` | Psy-Q's `_clr`: the size clipped to 1023x511, then a fill (02h) when x and w are multiples of 64, else a TILE with the drawing area opened and no offset, the area and offset put back (`gpu_info`, GP1(10h)) |
| `PutDrawEnv` | E3h/E4h/E5h (area, offset), E1h (page, dither, draw-to-display), E2h (texture window), plus the `isbg` clear: a 02h fill when x and w are multiples of 64, otherwise a TILE drawn back through the offset, as LIBGPU does |
| `PutDispEnv` | the display area (24-bit mode: w * 2 / 3), then `gpu_frame_shown` (the `--dump-frames` hook) |
| `DrawOTag`, `DrawPrim` | the OT walk / one primitive, drawn **synchronously**: `DrawSync` has nothing to wait for |
| `ResetGraph(0/3)`, `SetDispMask` | `gpu_reset`, the display enable |

`gp0.c` parses the GP0 command stream: every polygon (20h-3Fh), rectangle (60h-7Fh),
line and polyline (40h-5Fh), fill (02h), VRAM copy (80h), CPU-to-VRAM (A0h) and the
E1h-E6h state commands. `raster.c` draws them:

- **Coverage**: edge functions with the top-left rule (right and bottom edges left out). A
  quad is the triangles (v0,v1,v2) and (v1,v2,v3). A polygon 1024 or more wide or 512 or more
  tall is not drawn. Everything is clipped to the drawing area (inclusive), after the offset.
- **Interpolation**: colour and UV gradients in 12-bit fixed point,
  `one_div = (1 << 44) / area` and `grad = (one_div * num + 0xffffffff) >> 32`, with a half
  bias at the triangle's leftmost vertex.
- **Textures**: 4-bit and 8-bit through a CLUT, and 15-bit direct. The texture page, the texture
  window (E2h) and a textured polygon's page bits (`mode & 0x9ff`) all apply. Texel 0x0000 is
  transparent.
- **Blending**: `(texel * colour) >> 7` per channel, saturating. Raw-texture primitives skip it.
- **Dithering**: the 4x4 matrix, with E1h bit 9, on Gouraud and texture-blended primitives;
  never on rectangles or flat untextured ones.
- **Semi-transparency**: modes 0-3 (B/2+F/2, B+F, B-F, B+F/4). With a texture it applies only
  where the texel's bit 15 is set.
- **Mask** (E6h): the set and check bits.

### Ordering-table links

The OT holds 24-bit links: LIBGPU's `setaddr` and the game's own `mesh_set_ot` store
`p & 0xffffff`. A 64-bit host needs the upper bits back. `gpu_link.c` knows three
regions where primitives and tables live:

- the program image (the PE's `SizeOfImage` on Windows, `__executable_start` to `_end` on Linux);
- the main-RAM arena (`port/platform/memory.c`);
- the stack of the code that called `DrawOTag` (256 KiB down from a marker set by each walk).

A link is resolved in the region of the current primitive if it can be, otherwise in the
others. The nearest candidate wins, and every link that two regions could both claim is
counted. `memory.c` puts the arena in a 4 MiB slot of a 16 MiB block, chosen so that its low
24 bits never overlap the image's, so links between the image and the arena never collide.
On all ten state-compare schedules the walk counts 0 unresolved and 0 ambiguous links (`-v` prints
`gpu_report`). M2 removes the need: the game-level renderer does not walk PS1 tables.

### What is not modelled

- Interlace and the `dfe` (draw-to-display) field timing. The game runs 320x240, not
  interlaced.
- GPU timing: drawing is instant. `DrawSync` and the GPU callbacks behave as in M0, so game
  timing is unchanged (the state comparison and `--timing` replay still match on every
  schedule).
- Lines are drawn but the game does not use them (none in the census).

## Primitive census

The primitives every state-compare schedule draws, together. The boot run (300 frames) uses
all of them except 3Ah (G4 semi) and 22h (F3 semi).

| op | primitive | | op | primitive |
| --- | --- | --- | --- | --- |
| 02 | fill | | 34 | GT3 |
| 24 | FT3 | | 36 | GT3 semi |
| 26 | FT3 semi | | 3a | G4 semi |
| 2a | F4 semi | | 3c | GT4 |
| 2c | FT4 | | 3e | GT4 semi |
| 2e | FT4 semi | | 66 | SPRT semi (sized) |
| 22 | F3 semi | | | |

VRAM copy (80h) and CPU-to-VRAM (A0h) arrive through `MoveImage` and `LoadImage`.

## Checking against the retail game

`tools/frame-compare` (README there) rides on the state comparison. Both sides dump all of
VRAM every Nth captured frame of a schedule. PCSX-Redux 6d083a39 runs in the Decomp WSL distro
and dumps through `state.lua`; the port dumps with `--vram-out`, which exists only in the
comparison build. The state must match first. `ST_VRAM_AT=vblank` dumps at the vblank after
the capture. This is needed because in menu loops PCSX-Redux's drawing has not finished at
the capture point, which shows up as a whole menu frame "differing".

PCSX-Redux's soft GPU is a reference, not the hardware. It differs in two ways that matter
here:

1. It dithers only Gouraud-shaded primitives, never flat texture-blended ones (the hardware
   dithers both, psx-spx).
2. It walks polygon edges in its own fixed point, so UVs and colours round differently by a
   step here and there.

`ST_GPU_REDUX=1` makes the oracle follow (1), so a comparison isolates real differences. The
default stays the hardware behaviour.

### Results

Frame buffers (x < 320, y < 480), every 10th captured frame, dumped at the vblank:

| schedule | frames | hardware mode | `ST_GPU_REDUX=1` | identical frames (REDUX) | differing pixels (REDUX): off-by-1 / near / far |
| --- | --- | --- | --- | --- | --- |
| s_main | 23 | 97.57% | 98.45% | 2 | 44311 / 9908 / 597 |
| s_area | 73 | 90.86% | 99.04% | 12 | 83629 / 22122 / 1539 |
| s_combat | 77 | 85.91% | 96.87% | 7 | 299778 / 63294 / 7422 |
| s_items | 101 | 86.97% | 97.50% | 7 | 315332 / 63698 / 8542 |

The state comparison matched on every run (all captured frames identical), so both sides drew
the same game state. In s_combat and s_items most of what differs is the full-screen FT4 semi
overlays (the item-pickup and menu backdrops), large quads where UV rounding shows. The
s_items menu frames themselves are 99.1-99.7% the same.

The rest of VRAM (textures, CLUTs) was 99.74-99.77% the same at first: `ClearImage` passed
TITLE's and OPTXT's whole-VRAM clear (1024x512) to GP0(02h) as it was, where the sizes are 10
and 9 bits, so it cleared nothing and the port's ST.EXE started on what the front-end programs
had left. Since `ClearImage` follows LIBGPU's `_clr` (above) the rest of VRAM is identical on
s_soak (182 dumps, power-on to a second game) and in the front-end programs' dumps
(`tools/state-compare`, `ST_FE_VRAM_EVERY`). `st_libgpu_test` checks the clear.

### What the differences are

- **Fills, LoadImage, MoveImage**: identical everywhere (per-primitive breakdown from the
  port's `.ops` record of which command wrote each pixel).
- **Coverage**: no pixel is drawn on one side and not the other. The edges and the fill rule
  agree.
- **Off-by-1 / near on FT4 and GT4**: almost all of what is left. These are colour and UV
  rounding, with an occasional neighbouring texel picked on large textured quads. The largest
  share is the full-screen FT4 semi overlays (item pickup, menus). Variants of the
  interpolation were tried on s_main (REDUX mode):
  - truncated gradients: 98.69% (round-up gives 98.45%; round-up was kept because only one
    schedule was tried);
  - no half bias: 57%;
  - other bias vertices: worse.

  PCSX-Redux's own edge walk is GPL and was not copied. Most of the remaining error is one
  5-bit step.
- **Hardware mode vs `ST_GPU_REDUX=1`**: the gap is the dithering of flat textured blending,
  so it is expected.

A visible-window check (windowed GL present, pacing, keyboard and gamepad) is still owed. All
the automated checks run headless.
