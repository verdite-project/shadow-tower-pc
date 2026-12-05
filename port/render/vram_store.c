/*
 * The VRAM store (port/render/vram_store.h): the transfers, with the PS1's wrapping and mask rules
 * (moved here from the M1 oracle's gp0.c unchanged), and the dirty-tile map the native renderer
 * uploads from. Host code with no host headers, so the game side can share the header.
 */
#include "vram_store.h"

unsigned short vram_store[VRAM_STORE_W * VRAM_STORE_H];
unsigned int vram_store_generation;

/* one bit per tile, a 16-bit word per tile row */
static unsigned short dirty_rows[VRAM_TILES_Y];

#define AT(x, y) (((y) & (VRAM_STORE_H - 1)) * VRAM_STORE_W + ((x) & (VRAM_STORE_W - 1)))

void vram_store_touch(int x, int y, int w, int h) {
    int tx0, tx1, ty0, ty1, ty;
    unsigned int bits;

    if (w <= 0 || h <= 0) {
        return;
    }
    vram_store_generation++;
    if (w >= VRAM_STORE_W || h >= VRAM_STORE_H) {
        if (w >= VRAM_STORE_W) {
            x = 0;
            w = VRAM_STORE_W;
        }
        if (h >= VRAM_STORE_H) {
            y = 0;
            h = VRAM_STORE_H;
        }
    }
    x &= VRAM_STORE_W - 1;
    y &= VRAM_STORE_H - 1;
    /* a rectangle past the right or bottom edge wraps: mark both parts */
    if (x + w > VRAM_STORE_W) {
        vram_store_touch(0, y, x + w - VRAM_STORE_W, h);
        w = VRAM_STORE_W - x;
    }
    if (y + h > VRAM_STORE_H) {
        vram_store_touch(x, 0, w, y + h - VRAM_STORE_H);
        h = VRAM_STORE_H - y;
    }
    tx0 = x / VRAM_TILE_W;
    tx1 = (x + w - 1) / VRAM_TILE_W;
    ty0 = y / VRAM_TILE_H;
    ty1 = (y + h - 1) / VRAM_TILE_H;
    bits = ((1u << (tx1 + 1)) - 1) & ~((1u << tx0) - 1);
    for (ty = ty0; ty <= ty1; ty++) {
        dirty_rows[ty] |= (unsigned short)bits;
    }
}

void vram_store_touch_all(void) {
    vram_store_touch(0, 0, VRAM_STORE_W, VRAM_STORE_H);
}

int vram_store_take_dirty(VramRect *out, int max) {
    int n = 0, ty, tx;

    if (max <= 0) {
        return 0;
    }
    for (ty = 0; ty < VRAM_TILES_Y; ty++) {
        unsigned int row = dirty_rows[ty];

        dirty_rows[ty] = 0;
        tx = 0;
        while (row >> tx) {
            int start, end;

            while (!((row >> tx) & 1)) {
                tx++;
            }
            start = tx;
            while (tx < VRAM_TILES_X && ((row >> tx) & 1)) {
                tx++;
            }
            end = tx;
            {
                VramRect r = { start * VRAM_TILE_W, ty * VRAM_TILE_H, (end - start) * VRAM_TILE_W, VRAM_TILE_H };
                VramRect *last = n > 0 ? &out[n - 1] : 0;

                if (last != 0 && last->x == r.x && last->w == r.w && last->y + last->h == r.y) {
                    last->h += r.h; /* the same run as the row above */
                } else if (n < max) {
                    out[n++] = r;
                } else {
                    /* out of room: the last rectangle grows to cover this one too */
                    int x0 = last->x < r.x ? last->x : r.x;
                    int y0 = last->y < r.y ? last->y : r.y;
                    int x1 = last->x + last->w > r.x + r.w ? last->x + last->w : r.x + r.w;
                    int y1 = last->y + last->h > r.y + r.h ? last->y + last->h : r.y + r.h;

                    last->x = x0;
                    last->y = y0;
                    last->w = x1 - x0;
                    last->h = y1 - y0;
                }
            }
        }
    }
    return n;
}

void vram_store_load(int x, int y, int w, int h, const unsigned short *src, unsigned int set_mask, int check_mask,
    unsigned char *op_map, unsigned char op) {
    int row, col;

    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            int i = AT(x + col, y + row);

            if (!(check_mask && (vram_store[i] & 0x8000))) {
                vram_store[i] = (unsigned short)(src[row * w + col] | set_mask);
                if (op_map) {
                    op_map[i] = op;
                }
            }
        }
    }
    vram_store_touch(x, y, w, h);
}

void vram_store_read(int x, int y, int w, int h, unsigned short *dst) {
    int row, col;

    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            dst[row * w + col] = vram_store[AT(x + col, y + row)];
        }
    }
}

/* one row at a time through a buffer, bottom up when the destination lies below the source:
 * an overlapping copy moves the rectangle whole (LIBGPU's MoveImage, as M0 had it) */
void vram_store_move(int x, int y, int w, int h, int to_x, int to_y, unsigned int set_mask, int check_mask,
    unsigned char *op_map, unsigned char op) {
    unsigned short line[VRAM_STORE_W];
    int i, col;

    if (w <= 0 || h <= 0) {
        return;
    }
    if (w > VRAM_STORE_W) {
        w = VRAM_STORE_W;
    }
    for (i = 0; i < h; i++) {
        int row = to_y > y ? h - 1 - i : i;

        for (col = 0; col < w; col++) {
            line[col] = vram_store[AT(x + col, y + row)];
        }
        for (col = 0; col < w; col++) {
            int d = AT(to_x + col, to_y + row);

            if (!(check_mask && (vram_store[d] & 0x8000))) {
                vram_store[d] = (unsigned short)(line[col] | set_mask);
                if (op_map) {
                    op_map[d] = op;
                }
            }
        }
    }
    vram_store_touch(to_x, to_y, w, h);
}

void vram_store_fill(int x, int y, int w, int h, unsigned int rgb24, unsigned char *op_map, unsigned char op) {
    unsigned short c =
        (unsigned short)(((rgb24 >> 3) & 31) | ((rgb24 >> 11) & 31) << 5 | ((rgb24 >> 19) & 31) << 10);
    int row, col;

    x &= 0x3f0;
    y &= 0x1ff;
    w = ((w & 0x3ff) + 15) & ~15;
    h &= 0x1ff;
    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            int i = AT(x + col, y + row);

            vram_store[i] = c;
            if (op_map) {
                op_map[i] = op;
            }
        }
    }
    vram_store_touch(x, y, w, h);
}
