/*
 * TEMPORARY (port/gpu/README.md): the oracle's command processor. GP0 words in
 * (from LIBGPU's primitives, ordering tables and environments), VRAM out; the
 * VRAM transfers and the display.
 */
#include "gpu_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/savestate.h>

unsigned short gpu_vram[GPU_VRAM_W * GPU_VRAM_H];
GpuDrawState gpu_ds;
GpuStats gpu_stats;
uint8_t gpu_current_op;
uint8_t gpu_pixel_op[GPU_VRAM_W * GPU_VRAM_H];

static GpuDisplay display;

/* save states (port/include/port/savestate.h): VRAM, the drawing state, the display. Not the
 * statistics or the frame-compare per-pixel command record. */
static void quirks_init(void) {
    if (gpu_redux_quirks < 0) {
        const char *q = getenv("ST_GPU_REDUX");

        gpu_redux_quirks = q != NULL && q[0] == '1';
    }
}

void port_gpu_state(PortStateIo *io) {
    quirks_init(); /* (a state loaded before the game's first ResetGraph) */
    PORT_STATE(io, gpu_vram);
    PORT_STATE(io, gpu_ds);
    PORT_STATE(io, display);
    PORT_STATE(io, gpu_current_op);
}

static inline int sext11(int v) {
    return (int)((unsigned int)v << 21) >> 21;
}

void gpu_reset(void) {
    quirks_init();
    memset(&gpu_ds, 0, sizeof gpu_ds);
    memset(&display, 0, sizeof display);
}

/* ---- VRAM transfers --------------------------------------------------------------------------- */

void gpu_load_image(int x, int y, int w, int h, const unsigned short *src) {
    int row, col;

    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            uint16_t *d = &VRAM(x + col, y + row);

            if (!(gpu_ds.check_mask && (*d & 0x8000))) {
                *d = (uint16_t)(src[row * w + col] | gpu_ds.set_mask);
                gpu_pixel_op[d - gpu_vram] = 0xa0;
            }
        }
    }
}

void gpu_store_image(int x, int y, int w, int h, unsigned short *dst) {
    int row, col;

    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            dst[row * w + col] = VRAM(x + col, y + row);
        }
    }
}

/* one row at a time through a buffer, bottom up when the destination lies below the source:
 * an overlapping copy moves the rectangle whole (LIBGPU's MoveImage, as M0 had it) */
void gpu_move_image(int x, int y, int w, int h, int to_x, int to_y) {
    uint16_t line[GPU_VRAM_W];
    int i, col;

    if (w <= 0 || h <= 0) {
        return;
    }
    if (w > GPU_VRAM_W) {
        w = GPU_VRAM_W;
    }
    for (i = 0; i < h; i++) {
        int row = to_y > y ? h - 1 - i : i;

        for (col = 0; col < w; col++) {
            line[col] = VRAM(x + col, y + row);
        }
        for (col = 0; col < w; col++) {
            uint16_t *d = &VRAM(to_x + col, to_y + row);

            if (!(gpu_ds.check_mask && (*d & 0x8000))) {
                *d = (uint16_t)(line[col] | gpu_ds.set_mask);
                gpu_pixel_op[d - gpu_vram] = 0x80;
            }
        }
    }
}

void gpu_fill(int x, int y, int w, int h, unsigned int rgb24) {
    uint16_t c = (uint16_t)(((rgb24 >> 3) & 31) | ((rgb24 >> 11) & 31) << 5 | ((rgb24 >> 19) & 31) << 10);
    int row, col;

    x &= 0x3f0;
    y &= 0x1ff;
    w = ((w & 0x3ff) + 15) & ~15;
    h &= 0x1ff;
    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            VRAM(x + col, y + row) = c;
            gpu_pixel_op[((y + row) & (GPU_VRAM_H - 1)) * GPU_VRAM_W + ((x + col) & (GPU_VRAM_W - 1))] = 0x02;
        }
    }
}

unsigned int gpu_info(int index) {
    switch (index) {
    case 2:
        return gpu_ds.window;
    case 3:
        return (unsigned int)gpu_ds.area_x1 | (unsigned int)gpu_ds.area_y1 << 10;
    case 4:
        return (unsigned int)gpu_ds.area_x2 | (unsigned int)gpu_ds.area_y2 << 10;
    case 5:
        return ((unsigned int)gpu_ds.ofs_x & 0x7ff) | ((unsigned int)gpu_ds.ofs_y & 0x7ff) << 11;
    default:
        return 0;
    }
}

unsigned int gpu_status_mode(void) {
    return gpu_ds.mode & 0x7ff;
}

/* ---- GP0 ------------------------------------------------------------------------------------ */

static void vertex_xy(GpuVertex *v, uint32_t word) {
    v->x = sext11(sext11((int)(word & 0xffff)) + gpu_ds.ofs_x);
    v->y = sext11(sext11((int)(word >> 16)) + gpu_ds.ofs_y);
}

static void vertex_rgb(GpuVertex *v, uint32_t word) {
    v->r = (int)(word & 0xff);
    v->g = (int)((word >> 8) & 0xff);
    v->b = (int)((word >> 16) & 0xff);
}

/* how many words the command starting with `w` takes (polylines: 0, they end with a marker) */
static int command_words(uint32_t w) {
    uint32_t op = w >> 24;

    if (op == 0x02) {
        return 3;
    }
    if (op >= 0x20 && op < 0x40) {
        int n = op & 0x08 ? 4 : 3;
        int per = 1 + (op & 0x04 ? 1 : 0) + (op & 0x10 ? 1 : 0);

        return 1 + n * per - (op & 0x10 ? 1 : 0);
    }
    if (op >= 0x40 && op < 0x60) {
        if (op & 0x08) {
            return 0;
        }
        return op & 0x10 ? 4 : 3;
    }
    if (op >= 0x60 && op < 0x80) {
        return 2 + (op & 0x04 ? 1 : 0) + ((op & 0x18) == 0 ? 1 : 0);
    }
    if (op >= 0x80 && op < 0xa0) {
        return 4;
    }
    if (op >= 0xa0 && op < 0xe0) {
        return 3; /* CPU<->VRAM: the data follows (A0h) */
    }
    return 1;
}

static void draw_polygon(const uint32_t *w) {
    uint32_t op = w[0] >> 24;
    int n = op & 0x08 ? 4 : 3;
    int flags = (op & 0x10 ? GPU_GOURAUD : 0) | (op & 0x04 ? GPU_TEXTURED : 0) | (op & 0x02 ? GPU_SEMI : 0) |
                (op & 0x04 && op & 0x01 ? GPU_RAW : 0);
    GpuVertex v[4];
    GpuTexture tex;
    uint32_t clut = 0, tpage = gpu_ds.mode;
    int i, k = 0, abr;

    memset(v, 0, sizeof v);
    vertex_rgb(&v[0], w[k++]);
    for (i = 0; i < n; i++) {
        if (i > 0) {
            if (flags & GPU_GOURAUD) {
                vertex_rgb(&v[i], w[k++]);
            } else {
                v[i].r = v[0].r, v[i].g = v[0].g, v[i].b = v[0].b;
            }
        }
        vertex_xy(&v[i], w[k++]);
        if (flags & GPU_TEXTURED) {
            v[i].u = (int)(w[k] & 0xff);
            v[i].v = (int)((w[k] >> 8) & 0xff);
            if (i == 0) {
                clut = w[k] >> 16;
            } else if (i == 1) {
                tpage = w[k] >> 16;
            }
            k++;
        }
    }
    if (flags & GPU_TEXTURED) {
        /* a textured polygon's page becomes the drawing mode's (GP0(E1h) bits 0..8 and 11) */
        gpu_ds.mode = (gpu_ds.mode & ~0x9ffu) | (tpage & 0x9ff);
        gpu_texture_setup(&tex, tpage, clut);
    }
    abr = (int)((gpu_ds.mode >> 5) & 3);
    gpu_triangle(&v[0], &v[1], &v[2], flags, &tex, abr);
    if (n == 4) {
        gpu_triangle(&v[1], &v[2], &v[3], flags, &tex, abr);
    }
}

static void draw_rect(const uint32_t *w) {
    uint32_t op = w[0] >> 24;
    int flags = (op & 0x04 ? GPU_TEXTURED : 0) | (op & 0x02 ? GPU_SEMI : 0) | (op & 0x04 && op & 0x01 ? GPU_RAW : 0);
    GpuVertex v;
    GpuTexture tex;
    int k = 2, rw, rh;

    memset(&v, 0, sizeof v);
    vertex_rgb(&v, w[0]);
    vertex_xy(&v, w[1]);
    if (flags & GPU_TEXTURED) {
        v.u = (int)(w[2] & 0xff);
        v.v = (int)((w[2] >> 8) & 0xff);
        gpu_texture_setup(&tex, gpu_ds.mode, w[2] >> 16);
        k++;
    }
    switch (op & 0x18) {
    case 0x00:
        rw = (int)(w[k] & 0x3ff);
        rh = (int)((w[k] >> 16) & 0x1ff);
        break;
    case 0x08:
        rw = rh = 1;
        break;
    case 0x10:
        rw = rh = 8;
        break;
    default:
        rw = rh = 16;
        break;
    }
    gpu_rect(v.x, v.y, rw, rh, &v, flags, &tex, (int)((gpu_ds.mode >> 5) & 3));
}

static void draw_line(GpuVertex *a, GpuVertex *b, uint32_t op) {
    int flags = (op & 0x10 ? GPU_GOURAUD : 0) | (op & 0x02 ? GPU_SEMI : 0);

    if (!(flags & GPU_GOURAUD)) {
        b->r = a->r, b->g = a->g, b->b = a->b;
    }
    gpu_line(a, b, flags, (int)((gpu_ds.mode >> 5) & 3));
}

static void set_environment(uint32_t w) {
    switch (w >> 24) {
    case 0xe1:
        gpu_ds.mode = w & 0x3fff;
        break;
    case 0xe2:
        gpu_ds.window = w & 0xfffff;
        break;
    case 0xe3:
        gpu_ds.area_x1 = (int)(w & 0x3ff);
        gpu_ds.area_y1 = (int)((w >> 10) & 0x1ff);
        break;
    case 0xe4:
        gpu_ds.area_x2 = (int)(w & 0x3ff);
        gpu_ds.area_y2 = (int)((w >> 10) & 0x1ff);
        break;
    case 0xe5:
        gpu_ds.ofs_x = sext11((int)(w & 0x7ff));
        gpu_ds.ofs_y = sext11((int)((w >> 11) & 0x7ff));
        break;
    case 0xe6:
        gpu_ds.set_mask = w & 1 ? 0x8000 : 0;
        gpu_ds.check_mask = (w >> 1) & 1;
        break;
    default:
        break;
    }
}

void gpu_gp0(const unsigned int *words, int count) {
    int i = 0;

    while (i < count) {
        uint32_t w = words[i];
        uint32_t op = w >> 24;
        int n = command_words(w);

        gpu_current_op = (uint8_t)op;
        if (op >= 0x40 && op < 0x60 && (op & 0x08)) {
            /* a polyline: vertices until the 0x5xxx5xxx marker */
            int gouraud = (op & 0x10) != 0;
            GpuVertex a, b;
            int k = i + 1;

            memset(&a, 0, sizeof a);
            vertex_rgb(&a, w);
            if (k < count) {
                vertex_xy(&a, words[k++]);
            }
            while (k < count) {
                memset(&b, 0, sizeof b);
                if (gouraud) {
                    if ((words[k] & 0xf000f000) == 0x50005000) {
                        k++;
                        break;
                    }
                    vertex_rgb(&b, words[k++]);
                    if (k >= count) {
                        break;
                    }
                }
                if ((words[k] & 0xf000f000) == 0x50005000) {
                    k++;
                    break;
                }
                vertex_xy(&b, words[k++]);
                draw_line(&a, &b, op);
                a = b;
            }
            gpu_stats.prims++;
            gpu_stats.census[op]++;
            i = k;
            continue;
        }
        if (i + n > count) {
            gpu_stats.unknown_commands++;
            return; /* a command cut short by the packet's length */
        }
        if (op >= 0x20 && op < 0x40) {
            draw_polygon(&words[i]);
        } else if (op >= 0x40 && op < 0x60) {
            GpuVertex a, b;

            memset(&a, 0, sizeof a);
            memset(&b, 0, sizeof b);
            vertex_rgb(&a, w);
            vertex_xy(&a, words[i + 1]);
            if (op & 0x10) {
                vertex_rgb(&b, words[i + 2]);
                vertex_xy(&b, words[i + 3]);
            } else {
                vertex_xy(&b, words[i + 2]);
            }
            draw_line(&a, &b, op);
        } else if (op >= 0x60 && op < 0x80) {
            draw_rect(&words[i]);
        } else if (op == 0x02) {
            gpu_fill((int)(words[i + 1] & 0xffff), (int)(words[i + 1] >> 16), (int)(words[i + 2] & 0xffff),
                (int)(words[i + 2] >> 16), w & 0xffffff);
        } else if (op >= 0x80 && op < 0xa0) {
            gpu_move_image((int)(words[i + 1] & 0x3ff), (int)((words[i + 1] >> 16) & 0x1ff),
                (int)((((words[i + 3] & 0xffff) - 1) & 0x3ff) + 1), (int)((((words[i + 3] >> 16) - 1) & 0x1ff) + 1),
                (int)(words[i + 2] & 0x3ff), (int)((words[i + 2] >> 16) & 0x1ff));
        } else if (op >= 0xa0 && op < 0xc0) {
            int x = (int)(words[i + 1] & 0x3ff), y = (int)((words[i + 1] >> 16) & 0x1ff);
            int rw = (int)((((words[i + 2] & 0xffff) - 1) & 0x3ff) + 1);
            int rh = (int)((((words[i + 2] >> 16) - 1) & 0x1ff) + 1);
            int data = (rw * rh + 1) / 2;

            if (i + 3 + data > count) {
                gpu_stats.unknown_commands++;
                return;
            }
            gpu_load_image(x, y, rw, rh, (const unsigned short *)&words[i + 3]);
            n += data;
        } else if (op >= 0xe1 && op <= 0xe6) {
            set_environment(w);
        } else if (op == 0x00 || op == 0x01 || (op >= 0x03 && op < 0x20) || (op >= 0xc0 && op < 0xe1) || op >= 0xe7) {
            /* no drawing: a NOP, the texture cache, VRAM->CPU (read with StoreImage) */
        }
        if ((op >= 0x20 && op < 0x80) || op == 0x02) {
            gpu_stats.prims++;
            gpu_stats.census[op]++;
        }
        i += n;
    }
}

/* the draw census (comparison build, port/platform/draw_census.c): NULL unless it is on */
void (*gpu_census_prim_hook)(const void *prim, int from_drawprim);
void (*gpu_census_walk_hook)(void);

void gpu_draw_prim(const void *prim) {
    const uint32_t *p = (const uint32_t *)prim;

    if (gpu_census_prim_hook && (p[0] >> 24)) {
        gpu_census_prim_hook(prim, 1);
    }

    gpu_gp0(p + 1, (int)(p[0] >> 24));
}

void gpu_draw_otag(const void *start) {
    const uint32_t *p = (const uint32_t *)start;
    unsigned int n = 0;
    volatile char marker = 0;

    gpu_link_begin((const void *)&marker);
    gpu_stats.otags++;
    if (gpu_census_walk_hook) {
        gpu_census_walk_hook();
    }
    while (p != NULL) {
        uint32_t tag = p[0];
        uint32_t link = tag & 0xffffff;

        if (tag >> 24) {
            if (gpu_census_prim_hook) {
                gpu_census_prim_hook(p, 0);
            }
            gpu_gp0(p + 1, (int)(tag >> 24));
        }
        if (link == 0xffffff) {
            break;
        }
        if (++n > 1u << 22) {
            gpu_stats.bad_links++;
            break; /* a loop in the table */
        }
        p = gpu_link_resolve(link, p);
    }
}

/* ---- the display ------------------------------------------------------------------------------ */

void gpu_set_display(int x, int y, int w, int h, int interlace, int rgb24) {
    display.x = x & 0x3ff;
    display.y = y & 0x1ff;
    display.w = w < 0 ? 0 : w > GPU_VRAM_W ? GPU_VRAM_W : w;
    display.h = h < 0 ? 0 : h > GPU_VRAM_H ? GPU_VRAM_H : h;
    display.interlace = interlace;
    display.rgb24 = rgb24;
}

void gpu_set_display_enabled(int enabled) {
    display.enabled = enabled;
}

void gpu_get_display(GpuDisplay *out) {
    *out = display;
}

static inline uint8_t c5to8(unsigned int c) {
    return (uint8_t)((c << 3) | (c >> 2));
}

int gpu_display_rgba(unsigned char *out, int *w, int *h) {
    int x, y;

    *w = display.w;
    *h = display.h;
    if (display.w == 0 || display.h == 0) {
        *w = *h = 0;
        return 0;
    }
    for (y = 0; y < display.h; y++) {
        unsigned char *o = out + (size_t)y * (size_t)display.w * 4;

        for (x = 0; x < display.w; x++, o += 4) {
            if (!display.enabled) {
                o[0] = o[1] = o[2] = 0;
            } else if (display.rgb24) {
                /* 3 bytes a pixel from the VRAM byte stream of the row */
                int byte = x * 3;
                const uint8_t *row = (const uint8_t *)&gpu_vram[((display.y + y) & (GPU_VRAM_H - 1)) * GPU_VRAM_W];
                int bx = display.x * 2 + byte;

                o[0] = row[(bx + 0) & (GPU_VRAM_W * 2 - 1)];
                o[1] = row[(bx + 1) & (GPU_VRAM_W * 2 - 1)];
                o[2] = row[(bx + 2) & (GPU_VRAM_W * 2 - 1)];
            } else {
                uint16_t c = VRAM(display.x + x, display.y + y);

                o[0] = c5to8(c & 31);
                o[1] = c5to8((c >> 5) & 31);
                o[2] = c5to8((c >> 10) & 31);
            }
            o[3] = 255;
        }
    }
    return 1;
}

void gpu_report(void) {
    int i;

    fprintf(stderr, "[gpu] %u ordering tables, %u primitives, %u pixels; links: %u unresolved, %u ambiguous; "
                    "%u commands cut short\n",
        gpu_stats.otags, gpu_stats.prims, gpu_stats.pixels, gpu_stats.bad_links, gpu_stats.ambiguous_links,
        gpu_stats.unknown_commands);
    fprintf(stderr, "[gpu] census:");
    for (i = 0; i < 256; i++) {
        if (gpu_stats.census[i]) {
            fprintf(stderr, " %02x:%u", i, gpu_stats.census[i]);
        }
    }
    fprintf(stderr, "\n");
}
