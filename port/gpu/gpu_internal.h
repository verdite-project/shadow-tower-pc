/* TEMPORARY (port/gpu/README.md): what the oracle's files share. Host code. */
#ifndef PORT_GPU_INTERNAL_H
#define PORT_GPU_INTERNAL_H

#include <stdint.h>

#include "gpu.h"

#define VRAM(x, y) gpu_vram[((y) & (GPU_VRAM_H - 1)) * GPU_VRAM_W + ((x) & (GPU_VRAM_W - 1))]

/* the drawing state the GP0(E1h)..(E6h) commands set */
typedef struct {
    int area_x1, area_y1, area_x2, area_y2; /* the drawing area, inclusive */
    int ofs_x, ofs_y; /* the drawing offset, 11-bit signed */
    uint32_t mode; /* GP0(E1h) bits 0..13: texture page, semi-transparency, depth, dither, ... */
    uint32_t window; /* GP0(E2h) bits 0..19 */
    uint16_t set_mask; /* 0x8000 when GP0(E6h) bit 0 */
    int check_mask; /* GP0(E6h) bit 1 */
} GpuDrawState;

extern GpuDrawState gpu_ds;

/* for tools/frame-compare: the GP0 command being drawn, and per VRAM pixel the command that last
 * drew it (written beside each VRAM dump, gpu_dump_vram) */
extern uint8_t gpu_current_op;
extern uint8_t gpu_pixel_op[GPU_VRAM_W * GPU_VRAM_H];

/* a texture: page, depth and CLUT, with the texture window */
typedef struct {
    int base_x, base_y; /* the page, in VRAM pixels */
    int depth; /* 0: 4-bit CLUT, 1: 8-bit CLUT, 2 (or 3): 15-bit direct */
    int clut_x, clut_y;
    unsigned int u_and, u_or, v_and, v_or; /* the window: (u & u_and) | u_or */
} GpuTexture;

/* a vertex after the drawing offset */
typedef struct {
    int x, y;
    int r, g, b;
    int u, v;
} GpuVertex;

enum {
    GPU_GOURAUD = 1,
    GPU_TEXTURED = 2,
    GPU_SEMI = 4,
    GPU_RAW = 8,
};

/* page and window from a texpage halfword (GP0(E1h) bits) and the current window */
void gpu_texture_setup(GpuTexture *t, uint32_t tpage, uint32_t clut);

/* raster.c */
void gpu_triangle(const GpuVertex *v0, const GpuVertex *v1, const GpuVertex *v2, int flags,
    const GpuTexture *tex, int abr);
void gpu_rect(int x, int y, int w, int h, const GpuVertex *c, int flags, const GpuTexture *tex, int abr);
void gpu_line(const GpuVertex *a, const GpuVertex *b, int flags, int abr);

/* raster.c: PCSX-Redux's software GPU's ways where they differ from the hardware (ST_GPU_REDUX=1) */
extern int gpu_redux_quirks;

/* gpu_link.c: the host address of a 24-bit OT link met at `from` (NULL: none) */
const uint32_t *gpu_link_resolve(uint32_t link, const void *from);
void gpu_link_begin(const void *stack_here);

#endif
