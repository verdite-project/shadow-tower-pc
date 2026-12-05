/*
 * TEMPORARY (port/gpu/README.md): the oracle's rasteriser. Triangles, rectangles
 * and lines into VRAM, following the PS1 GPU as psx-spx documents it:
 *
 * - a triangle covers the pixels whose integer coordinates lie inside it, with
 *   the right and bottom edges left out (a top-left fill rule); one wider than
 *   1023 or taller than 511 pixels is not drawn;
 * - colours and texture coordinates are interpolated linearly from the vertices
 *   (no perspective), in 12-bit fixed point;
 * - a texel of 0x0000 is transparent; a textured primitive is semi-transparent
 *   only where its texel has bit 15 set;
 * - texture blending multiplies the texel by the colour / 128; dithering (when
 *   GP0(E1h) bit 9 is set) applies to Gouraud shading and texture blending,
 *   never to rectangles or flat untextured polygons;
 * - semi-transparency: B/2+F/2, B+F, B-F, B+F/4 per 5-bit channel;
 * - the mask bit: GP0(E6h) can skip pixels whose bit 15 is set, and set bit 15
 *   on what is drawn.
 */
#include "gpu_internal.h"

#include <stdlib.h>

/* ST_GPU_REDUX=1 (a diagnostic for tools/frame-compare): where PCSX-Redux's software GPU is known to
 * differ from the hardware, do as it does, to tell those differences from others
 * (docs/RENDERER_ORACLE.md) */
int gpu_redux_quirks = -1;

static const int8_t dither_matrix[4][4] = {
    { -4, 0, -3, 1 },
    { 2, -2, 3, -1 },
    { -3, 1, -4, 0 },
    { 3, -1, 2, -2 },
};

static inline int clamp8(int c) {
    return c < 0 ? 0 : c > 255 ? 255 : c;
}

/* the 8-bit colour as 5 bits, dithered at (x, y) or not */
static inline unsigned int to5(int c, int d) {
    return (unsigned int)clamp8(c + d) >> 3;
}

/* a texel channel (5 bits) times a colour channel (8 bits, 128 = 1.0) */
static inline unsigned int modulate(unsigned int t5, int c8, int d) {
    int v = (int)((t5 * (unsigned int)c8) >> 4) + d;
    v = v < 0 ? 0 : v;
    v >>= 3;
    return (unsigned int)(v > 31 ? 31 : v);
}

static inline uint16_t blend(uint16_t back, uint16_t front, int abr) {
    int br = back & 31, bg = (back >> 5) & 31, bb = (back >> 10) & 31;
    int fr = front & 31, fg = (front >> 5) & 31, fb = (front >> 10) & 31;
    int r, g, b;

    switch (abr) {
    case 0:
        r = (br + fr) >> 1, g = (bg + fg) >> 1, b = (bb + fb) >> 1;
        break;
    case 1:
        r = br + fr, g = bg + fg, b = bb + fb;
        break;
    case 2:
        r = br - fr, g = bg - fg, b = bb - fb;
        break;
    default:
        r = br + (fr >> 2), g = bg + (fg >> 2), b = bb + (fb >> 2);
        break;
    }
    r = r < 0 ? 0 : r > 31 ? 31 : r;
    g = g < 0 ? 0 : g > 31 ? 31 : g;
    b = b < 0 ? 0 : b > 31 ? 31 : b;
    return (uint16_t)(r | g << 5 | b << 10);
}

/* writes one pixel: the mask test, semi-transparency, the mask bit */
static inline void plot(int x, int y, uint16_t color, int semi, int abr) {
    uint16_t *d = &gpu_vram[y * GPU_VRAM_W + x];

    if (gpu_ds.check_mask && (*d & 0x8000)) {
        return;
    }
    if (semi) {
        color = (uint16_t)(blend(*d, color, abr) | (color & 0x8000));
    }
    *d = (uint16_t)(color | gpu_ds.set_mask);
    gpu_stats.pixels++;
    gpu_pixel_op[y * GPU_VRAM_W + x] = gpu_current_op;
}

void gpu_texture_setup(GpuTexture *t, uint32_t tpage, uint32_t clut) {
    uint32_t w = gpu_ds.window;
    unsigned int mask_x = (w & 31) * 8, mask_y = ((w >> 5) & 31) * 8;
    unsigned int off_x = ((w >> 10) & 31) * 8, off_y = ((w >> 15) & 31) * 8;

    t->base_x = (int)(tpage & 15) * 64;
    t->base_y = (int)((tpage >> 4) & 1) * 256;
    t->depth = (int)((tpage >> 7) & 3);
    t->clut_x = (int)(clut & 0x3f) * 16;
    t->clut_y = (int)((clut >> 6) & 0x1ff);
    t->u_and = ~mask_x & 0xff;
    t->u_or = off_x & mask_x;
    t->v_and = ~mask_y & 0xff;
    t->v_or = off_y & mask_y;
}

static inline uint16_t texel(const GpuTexture *t, unsigned int u, unsigned int v) {
    u = ((u & t->u_and) | t->u_or) & 0xff;
    v = ((v & t->v_and) | t->v_or) & 0xff;
    switch (t->depth) {
    case 0: {
        uint16_t word = VRAM(t->base_x + (int)(u >> 2), t->base_y + (int)v);
        return VRAM(t->clut_x + ((word >> ((u & 3) * 4)) & 15), t->clut_y);
    }
    case 1: {
        uint16_t word = VRAM(t->base_x + (int)(u >> 1), t->base_y + (int)v);
        return VRAM(t->clut_x + ((word >> ((u & 1) * 8)) & 255), t->clut_y);
    }
    default:
        return VRAM(t->base_x + (int)u, t->base_y + (int)v);
    }
}

/* one pixel of a textured primitive: the texel, blended with the colour unless raw */
static inline void plot_textured(int x, int y, uint16_t t, int r, int g, int b, int flags, int dither,
    int abr) {
    uint16_t c;

    if (t == 0) {
        return;
    }
    if (flags & GPU_RAW) {
        c = t;
    } else {
        int d = dither ? dither_matrix[y & 3][x & 3] : 0;

        c = (uint16_t)(modulate(t & 31, r, d) | modulate((t >> 5) & 31, g, d) << 5 |
                       modulate((t >> 10) & 31, b, d) << 10 | (t & 0x8000));
    }
    plot(x, y, c, (flags & GPU_SEMI) && (t & 0x8000), abr);
}

/* ---- triangles ----------------------------------------------------------------------------- */

#define FRAC 12

typedef struct {
    int64_t dx, dy; /* per pixel, FRAC fraction bits */
    int64_t at0; /* the value at (0, 0), with the rounding half */
} Gradient;

/* the plane through the three vertices' values a0..a2: d/dx and d/dy, rounded up */
static void gradient(Gradient *g, const GpuVertex *v0, const GpuVertex *v1, const GpuVertex *v2, int a0,
    int a1, int a2, int64_t one_div, const GpuVertex *core, int a_core) {
    int64_t nx = (int64_t)(a1 - a0) * (v2->y - v0->y) - (int64_t)(a2 - a0) * (v1->y - v0->y);
    int64_t ny = (int64_t)(a2 - a0) * (v1->x - v0->x) - (int64_t)(a1 - a0) * (v2->x - v0->x);

    g->dx = (one_div * nx + 0xffffffffLL) >> 32;
    g->dy = (one_div * ny + 0xffffffffLL) >> 32;
    g->at0 = ((int64_t)a_core << FRAC) + (1 << (FRAC - 1)) - g->dx * core->x - g->dy * core->y;
}

/* an edge a->b of a triangle wound so that the inside is positive: E(x, y) = A*x + B*y + C;
 * points on it are inside only on a top or left edge */
typedef struct {
    int64_t a, b, c;
} Edge;

static void edge(Edge *e, const GpuVertex *p, const GpuVertex *q) {
    int dx = q->x - p->x, dy = q->y - p->y;
    int top_left = dy < 0 || (dy == 0 && dx > 0);

    e->a = -dy;
    e->b = dx;
    e->c = (int64_t)dy * p->x - (int64_t)dx * p->y - (top_left ? 0 : 1);
}

void gpu_triangle(const GpuVertex *v0, const GpuVertex *v1, const GpuVertex *v2, int flags,
    const GpuTexture *tex, int abr) {
    int min_x, max_x, min_y, max_y, x0, x1, y0, y1, x, y;
    int64_t area, one_div;
    const GpuVertex *core;
    Edge e0, e1, e2;
    Gradient gr = { 0, 0, 0 }, gg = { 0, 0, 0 }, gb = { 0, 0, 0 }, gu = { 0, 0, 0 }, gv = { 0, 0, 0 };
    int dither = (gpu_ds.mode & 0x200) &&
                 ((flags & GPU_GOURAUD) || (!gpu_redux_quirks && (flags & GPU_TEXTURED) && !(flags & GPU_RAW)));

    min_x = max_x = v0->x;
    min_y = max_y = v0->y;
    if (v1->x < min_x) min_x = v1->x;
    if (v2->x < min_x) min_x = v2->x;
    if (v1->x > max_x) max_x = v1->x;
    if (v2->x > max_x) max_x = v2->x;
    if (v1->y < min_y) min_y = v1->y;
    if (v2->y < min_y) min_y = v2->y;
    if (v1->y > max_y) max_y = v1->y;
    if (v2->y > max_y) max_y = v2->y;
    if (max_x - min_x >= 1024 || max_y - min_y >= 512) {
        return; /* the GPU skips a polygon this large */
    }
    area = (int64_t)(v1->x - v0->x) * (v2->y - v0->y) - (int64_t)(v2->x - v0->x) * (v1->y - v0->y);
    if (area == 0) {
        return;
    }
    if (area < 0) {
        const GpuVertex *t = v1;

        v1 = v2;
        v2 = t;
        area = -area;
    }
    x0 = min_x > gpu_ds.area_x1 ? min_x : gpu_ds.area_x1;
    x1 = max_x - 1 < gpu_ds.area_x2 ? max_x - 1 : gpu_ds.area_x2;
    y0 = min_y > gpu_ds.area_y1 ? min_y : gpu_ds.area_y1;
    y1 = max_y - 1 < gpu_ds.area_y2 ? max_y - 1 : gpu_ds.area_y2;
    if (x0 > x1 || y0 > y1) {
        return;
    }
    edge(&e0, v1, v2);
    edge(&e1, v2, v0);
    edge(&e2, v0, v1);

    /* the values are interpolated from the leftmost vertex (the topmost of those) */
    core = v0;
    if (v1->x < core->x || (v1->x == core->x && v1->y < core->y)) core = v1;
    if (v2->x < core->x || (v2->x == core->x && v2->y < core->y)) core = v2;
    one_div = ((int64_t)1 << (FRAC + 32)) / area;
    if (flags & GPU_GOURAUD) {
        gradient(&gr, v0, v1, v2, v0->r, v1->r, v2->r, one_div, core, core->r);
        gradient(&gg, v0, v1, v2, v0->g, v1->g, v2->g, one_div, core, core->g);
        gradient(&gb, v0, v1, v2, v0->b, v1->b, v2->b, one_div, core, core->b);
    }
    if (flags & GPU_TEXTURED) {
        gradient(&gu, v0, v1, v2, v0->u, v1->u, v2->u, one_div, core, core->u);
        gradient(&gv, v0, v1, v2, v0->v, v1->v, v2->v, one_div, core, core->v);

    }

    for (y = y0; y <= y1; y++) {
        int64_t w0 = e0.a * x0 + e0.b * y + e0.c;
        int64_t w1 = e1.a * x0 + e1.b * y + e1.c;
        int64_t w2 = e2.a * x0 + e2.b * y + e2.c;
        int64_t r = gr.at0 + gr.dx * x0 + gr.dy * y, g = gg.at0 + gg.dx * x0 + gg.dy * y;
        int64_t b = gb.at0 + gb.dx * x0 + gb.dy * y;
        int64_t u = gu.at0 + gu.dx * x0 + gu.dy * y, v = gv.at0 + gv.dx * x0 + gv.dy * y;

        for (x = x0; x <= x1; x++) {
            if ((w0 | w1 | w2) >= 0) {
                int cr = flags & GPU_GOURAUD ? clamp8((int)(r >> FRAC)) : v0->r;
                int cg = flags & GPU_GOURAUD ? clamp8((int)(g >> FRAC)) : v0->g;
                int cb = flags & GPU_GOURAUD ? clamp8((int)(b >> FRAC)) : v0->b;

                if (flags & GPU_TEXTURED) {
                    uint16_t t = texel(tex, (unsigned int)(u >> FRAC) & 0xff, (unsigned int)(v >> FRAC) & 0xff);

                    plot_textured(x, y, t, cr, cg, cb, flags, dither, abr);
                } else {
                    int d = dither ? dither_matrix[y & 3][x & 3] : 0;

                    plot(x, y, (uint16_t)(to5(cr, d) | to5(cg, d) << 5 | to5(cb, d) << 10), flags & GPU_SEMI, abr);
                }
            }
            w0 += e0.a;
            w1 += e1.a;
            w2 += e2.a;
            r += gr.dx, g += gg.dx, b += gb.dx, u += gu.dx, v += gv.dx;
        }
    }
}

/* ---- rectangles ---------------------------------------------------------------------------- */

/* TILE and SPRT: no dithering; a sprite's texture coordinates step one per pixel */
void gpu_rect(int x, int y, int w, int h, const GpuVertex *c, int flags, const GpuTexture *tex, int abr) {
    int x0 = x > gpu_ds.area_x1 ? x : gpu_ds.area_x1;
    int y0 = y > gpu_ds.area_y1 ? y : gpu_ds.area_y1;
    int x1 = x + w - 1 < gpu_ds.area_x2 ? x + w - 1 : gpu_ds.area_x2;
    int y1 = y + h - 1 < gpu_ds.area_y2 ? y + h - 1 : gpu_ds.area_y2;
    int px, py;

    for (py = y0; py <= y1; py++) {
        for (px = x0; px <= x1; px++) {
            if (flags & GPU_TEXTURED) {
                unsigned int u = (unsigned int)(c->u + (px - x)) & 0xff;
                unsigned int v = (unsigned int)(c->v + (py - y)) & 0xff;

                plot_textured(px, py, texel(tex, u, v), c->r, c->g, c->b, flags, 0, abr);
            } else {
                plot(px, py, (uint16_t)(to5(c->r, 0) | to5(c->g, 0) << 5 | to5(c->b, 0) << 10), flags & GPU_SEMI,
                    abr);
            }
        }
    }
}

/* ---- lines --------------------------------------------------------------------------------- */

/* both end points drawn, one pixel per step of the longer axis; Gouraud lines are dithered */
void gpu_line(const GpuVertex *a, const GpuVertex *b, int flags, int abr) {
    int dx = b->x - a->x, dy = b->y - a->y;
    int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    int dither = (gpu_ds.mode & 0x200) && (flags & GPU_GOURAUD);
    int64_t fx, fy, sx, sy, fr, fg, fb, sr = 0, sg = 0, sb = 0;
    int i;

    if (abs(dx) >= 1024 || abs(dy) >= 512) {
        return;
    }
    fx = ((int64_t)a->x << 16) + (1 << 15);
    fy = ((int64_t)a->y << 16) + (1 << 15);
    sx = steps ? ((int64_t)dx << 16) / steps : 0;
    sy = steps ? ((int64_t)dy << 16) / steps : 0;
    fr = (int64_t)a->r << 16, fg = (int64_t)a->g << 16, fb = (int64_t)a->b << 16;
    if ((flags & GPU_GOURAUD) && steps) {
        sr = ((int64_t)(b->r - a->r) << 16) / steps;
        sg = ((int64_t)(b->g - a->g) << 16) / steps;
        sb = ((int64_t)(b->b - a->b) << 16) / steps;
    }
    for (i = 0; i <= steps; i++) {
        int x = (int)(fx >> 16), y = (int)(fy >> 16);

        if (x >= gpu_ds.area_x1 && x <= gpu_ds.area_x2 && y >= gpu_ds.area_y1 && y <= gpu_ds.area_y2) {
            int d = dither ? dither_matrix[y & 3][x & 3] : 0;
            int r = (int)(fr >> 16), g = (int)(fg >> 16), bl = (int)(fb >> 16);

            plot(x, y, (uint16_t)(to5(r, d) | to5(g, d) << 5 | to5(bl, d) << 10), flags & GPU_SEMI, abr);
        }
        fx += sx, fy += sy, fr += sr, fg += sg, fb += sb;
    }
}
