# port/gpu: the M1 reference renderer (TEMPORARY)

> **Temporary.** This directory is the M1 "oracle": a software model of the PS1 GPU
> that draws the game's ordering tables at the PS1's own resolution. It exists to make
> M1 playable and to compare the port's picture with the retail game's. It is deleted
> once the M2 game-level renderer draws everything (the KF4/Eltale rule: no hybrid is
> left in play). Do not build features on it, and do not let M2 depend on it.

See [docs/RENDERER_ORACLE.md](../../docs/RENDERER_ORACLE.md) for what it does, how it
was checked against the retail game, and what is left.

| File | What |
| --- | --- |
| `gpu.h` | the interface LIBGPU (`port/sdk/gpu.c`) and the platform layer use; safe for game-side code |
| `gp0.c` | the GP0 command stream (VRAM itself is `port/render/vram_store.c`'s, `gpu_vram` its alias), the drawing state, the ordering-table walk, the display area |
| `raster.c` | triangles, quads, rectangles and lines into VRAM (fill rule, interpolation, textures, dithering, semi-transparency, mask) |
| `gpu_link.c` | a 24-bit OT link back to the host address it came from |
| `dump.c` | `--dump-frames` PNGs (`port/render/render_png.c`) and raw VRAM dumps for `tools/frame-compare` |

Deleting it: remove this directory, `st_gpu` in `CMakeLists.txt`, the calls in
`port/sdk/gpu.c` (LIBGPU keeps the VRAM store, `port/render/vram_store.c`, for the game's
uploads and read-backs), the oracle comparison in `port/render/render.c` and `present_gl.c`'s use of `gpu_display_rgba`, and the frame-compare tool.
