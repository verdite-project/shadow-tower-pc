/*
 * TEMPORARY: the M1 reference renderer ("oracle"). See port/gpu/README.md and
 * docs/RENDERER_ORACLE.md. It is deleted once the M2 game-level renderer draws
 * everything; nothing may come to depend on it beyond M1.
 *
 * A software model of the PS1 GPU at its native resolution: 1024x512 16-bit
 * VRAM, the GP0 drawing commands and the display area. LIBGPU (port/sdk/gpu.c)
 * feeds it; the platform layer (port/platform) shows its display area.
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_GPU_H
#define PORT_GPU_H

#include "../render/vram_store.h"

#define GPU_VRAM_W VRAM_STORE_W
#define GPU_VRAM_H VRAM_STORE_H

#ifdef __cplusplus
extern "C" {
#endif

/* VRAM: 1024x512 pixels, bit 15 the mask bit, then 5 bits each of blue, green, red. It lives in
 * port/render/vram_store.c (M2), which outlives the oracle. */
#define gpu_vram vram_store

/* GP1(00h): the drawing state and the display back to power-on (VRAM is kept) */
void gpu_reset(void);

/* VRAM transfers, as GP0(A0h), GP0(C0h), GP0(80h) and GP0(02h) do them: coordinates wrap
 * around VRAM; the CPU and copy transfers keep the mask settings (GP0(E6h)); the fill ignores
 * them and the drawing area, and rounds x and w to 16 pixels. */
void gpu_load_image(int x, int y, int w, int h, const unsigned short *src);
void gpu_store_image(int x, int y, int w, int h, unsigned short *dst);
void gpu_move_image(int x, int y, int w, int h, int to_x, int to_y);
void gpu_fill(int x, int y, int w, int h, unsigned int rgb24);

/* What LIBGPU reads back from the GPU: GP1(10h)'s GPU info (index 2: the texture window, 3 and 4:
 * the drawing area's corners, 5: the offset, as the E2h..E5h commands set them; 0 otherwise) and
 * GPUSTAT bits 0..10 (the E1h draw mode: texture page, semi-transparency, depth, dither, dfe). */
unsigned int gpu_info(int index);
unsigned int gpu_status_mode(void);

/* GP0 command words (one or more whole commands), as a primitive's packet holds them */
void gpu_gp0(const unsigned int *words, int count);
/* a primitive: its tag word, then getlen() words of commands; the link is not followed */
void gpu_draw_prim(const void *prim);
/* walks an ordering table from `start` until the end tag (0xffffff), drawing each packet. The
 * links are 24 bits, as setaddr() and the game's own OT macros store them: the low 24 bits
 * of the host address. gpu_link.c finds the host address they belong to. */
void gpu_draw_otag(const void *start);
/* the same walk for the draw census alone: nothing is drawn (--renderer native) */
void gpu_census_otag(const void *start);
void gpu_census_prim(const void *prim);
/* the draw census (comparison build only, port/include/port/draw_census.h): called for each
 * primitive packet drawn (from_drawprim 0: an OT walk) and at the start of each OT walk */
extern void (*gpu_census_prim_hook)(const void *prim, int from_drawprim);
extern void (*gpu_census_walk_hook)(void);
/* port/render's comparison harness: when set, a primitive is drawn only if it returns nonzero
 * (--render-compare with --draw-only: the oracle draws only the paths being compared) */
extern int (*gpu_prim_filter)(const void *prim, int from_drawprim);
extern unsigned long gpu_prims_given;

/* the display (GP1(05h)..(08h)): the VRAM area shown, its size, 480-line interlace and
 * 24-bit colour; and GP1(03h) */
void gpu_set_display(int x, int y, int w, int h, int interlace, int rgb24);
void gpu_set_display_enabled(int enabled);

typedef struct {
    int x, y, w, h; /* the VRAM area shown (w in pixels: in 24-bit mode, 3 bytes each) */
    int interlace, rgb24, enabled;
} GpuDisplay;
void gpu_get_display(GpuDisplay *out);
/* the display area as RGBA8 rows (w*h*4 bytes; at most 1024x512); black while blanked.
 * Returns 0 and leaves *w and *h 0 when no display was set. */
int gpu_display_rgba(unsigned char *out, int *w, int *h);

/* dump.c: the game showed a new frame (PutDispEnv): counted, and written as a PNG under
 * --dump-frames every --dump-every'th time */
void gpu_frame_shown(void);
unsigned int gpu_frames_shown(void);
/* the whole VRAM, raw (1 MiB, little-endian halfwords, as PCSX-Redux's GPU.getVRAM()) */
int gpu_dump_vram(const char *path);
/* an RGB PNG from RGBA8 rows */
int gpu_write_png(const char *path, const unsigned char *rgba, int w, int h);

/* counts: drawn primitives and pixels, OT links that could not be resolved */
typedef struct {
    unsigned int otags, prims, pixels;
    unsigned int bad_links, ambiguous_links, unknown_commands;
    unsigned int census[256]; /* primitives drawn per GP0 command byte */
} GpuStats;
extern GpuStats gpu_stats;
/* writes the command census and the link counts (at exit, with -v) */
void gpu_report(void);

#ifdef __cplusplus
}
#endif

#endif
