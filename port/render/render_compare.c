/*
 * Picture comparison for the M2 comparison harness (port/render/render.h). Host code.
 *
 * The native renderer is compared with the oracle at 1x in the PS1 look, per draw path. It is
 * tolerance-based (docs/M2_RENDERER_PLAN.md 4): native projection is float and its blending 8-bit,
 * so colours may differ by one 5-bit step and coverage by a pixel along edges.
 * - same: every channel equal at 5 bits;
 * - near: no channel more than one 5-bit step off;
 * - off: more than that. An off pixel with a pixel within one pixel (3x3) of the same position in
 *   the other picture that is near is an "edge" pixel (coverage moved by a pixel), counted apart.
 * off_share is what a test gates on: (off - edge) / total.
 */
#include <stdlib.h>

#include "render.h"

static int c5(unsigned char c) {
    return c >> 3;
}

static int near_px(const unsigned char *a, const unsigned char *b) {
    int i;

    for (i = 0; i < 3; i++) {
        int d = c5(a[i]) - c5(b[i]);

        if (d > 1 || d < -1) {
            return 0;
        }
    }
    return 1;
}

static int same_px(const unsigned char *a, const unsigned char *b) {
    return c5(a[0]) == c5(b[0]) && c5(a[1]) == c5(b[1]) && c5(a[2]) == c5(b[2]);
}

void render_compare_rgba(const unsigned char *a, const unsigned char *b, int w, int h, RCompareStats *s,
    unsigned char *heat) {
    int x, y;

    s->w = w;
    s->h = h;
    s->total = (long)w * h;
    s->same = s->one_step = s->off = s->off_edge = 0;
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            const unsigned char *pa = a + ((size_t)y * (size_t)w + (size_t)x) * 4;
            const unsigned char *pb = b + ((size_t)y * (size_t)w + (size_t)x) * 4;
            unsigned char *o = heat ? heat + ((size_t)y * (size_t)w + (size_t)x) * 4 : NULL;
            unsigned char r = 0, g = 0, bl = 0;

            if (same_px(pa, pb)) {
                s->same++;
            } else if (near_px(pa, pb)) {
                s->one_step++;
                bl = 160;
            } else {
                int edge = 0, dx, dy;

                for (dy = -1; dy <= 1 && !edge; dy++) {
                    for (dx = -1; dx <= 1 && !edge; dx++) {
                        int xx = x + dx, yy = y + dy;

                        if ((dx || dy) && xx >= 0 && yy >= 0 && xx < w && yy < h) {
                            const unsigned char *qa = a + ((size_t)yy * (size_t)w + (size_t)xx) * 4;
                            const unsigned char *qb = b + ((size_t)yy * (size_t)w + (size_t)xx) * 4;

                            edge = near_px(pa, qb) || near_px(qa, pb);
                        }
                    }
                }
                s->off++;
                if (edge) {
                    s->off_edge++;
                    r = g = 220;
                } else {
                    r = 255;
                }
            }
            if (o) {
                o[0] = r;
                o[1] = g;
                o[2] = bl;
                o[3] = 255;
            }
        }
    }
    s->off_share = s->total ? (double)(s->off - s->off_edge) / (double)s->total : 0.0;
}
