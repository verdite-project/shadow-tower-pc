/*
 * LIBGPU. M0 has no renderer: VRAM is kept (1024x512 16-bit pixels), so what
 * the game uploads, copies and reads back behaves, and the drawing calls are
 * counted and dropped. The environment and primitive helpers fill their
 * records as LIBGPU does.
 */
#include <kf/lib/null.h>
#include <LIBGPU.H>
#include <LIBGTE.H>
#include <MEMORY.H>
#include <port/stubs.h>

typedef __typeof__(sizeof(0)) usize; /* size_t, without the host headers */

#define VRAM_W 1024
#define VRAM_H 512

static u_short vram[VRAM_W * VRAM_H];

/* a rectangle clipped to VRAM: 0 if nothing is left */
static int clip(const RECT *r, int *x, int *y, int *w, int *h) {
    *x = r->x & (VRAM_W - 1);
    *y = r->y & (VRAM_H - 1);
    *w = r->w;
    *h = r->h;
    if (*x + *w > VRAM_W) {
        *w = VRAM_W - *x;
    }
    if (*y + *h > VRAM_H) {
        *h = VRAM_H - *y;
    }
    return *w > 0 && *h > 0;
}

int LoadImage(RECT *rect, u_long *p) {
    const u_short *src = (const u_short *)p;
    int x, y, w, h, row;

    if (clip(rect, &x, &y, &w, &h)) {
        for (row = 0; row < h; row++) {
            memcpy(&vram[(y + row) * VRAM_W + x], src + row * rect->w, (usize)w * 2);
        }
    }
    return 0;
}

int StoreImage(RECT *rect, u_long *p) {
    u_short *dst = (u_short *)p;
    int x, y, w, h, row;

    if (clip(rect, &x, &y, &w, &h)) {
        for (row = 0; row < h; row++) {
            memcpy(dst + row * rect->w, &vram[(y + row) * VRAM_W + x], (usize)w * 2);
        }
    }
    return 0;
}

int MoveImage(RECT *rect, int dx, int dy) {
    RECT to = { (short)dx, (short)dy, rect->w, rect->h };
    int x, y, w, h, tx, ty, tw, th, row;

    if (clip(rect, &x, &y, &w, &h) && clip(&to, &tx, &ty, &tw, &th)) {
        w = w < tw ? w : tw;
        h = h < th ? h : th;
        for (row = 0; row < h; row++) {
            /* rows may overlap: memmove's order */
            int r = ty > y ? h - 1 - row : row;
            u_short line[VRAM_W];

            memcpy(line, &vram[(y + r) * VRAM_W + x], (usize)w * 2);
            memcpy(&vram[(ty + r) * VRAM_W + tx], line, (usize)w * 2);
        }
    }
    return 0;
}

int ClearImage(RECT *rect, u_char r, u_char g, u_char b) {
    u_short pixel = (u_short)(((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3));
    int x, y, w, h, row, col;

    if (clip(rect, &x, &y, &w, &h)) {
        for (row = 0; row < h; row++) {
            for (col = 0; col < w; col++) {
                vram[(y + row) * VRAM_W + x + col] = pixel;
            }
        }
    }
    return 0;
}

/* The ordering-table link of a primitive, as setaddr() stores it: the low 24 bits of its address.
 * LIBGTE's RCpoly* link the primitives they write through this (port/gte, stgte_prim_addr). */
static uint32_t gpu_prim_link(const void *prim) {
    return (uint32_t)(usize)prim & 0xffffffu;
}

int ResetGraph(int mode) {
    (void)mode;
    stgte_prim_addr = gpu_prim_link;
    return 0;
}

int SetGraphDebug(int level) {
    (void)level;
    return 0;
}

void SetDispMask(int mask) {
    (void)mask;
}

int DrawSync(int mode) {
    (void)mode;
    return 0;
}

/* the frame's ordering table: counted, not drawn (M0 has no renderer) */
void DrawOTag(u_long *p) {
    (void)p;
    PORT_STUB();
}

void DrawPrim(void *p) {
    (void)p;
    PORT_STUB();
}

static DRAWENV draw_env;
static DISPENV disp_env;

DRAWENV *PutDrawEnv(DRAWENV *env) {
    draw_env = *env;
    PORT_STUB();
    return env;
}

DISPENV *PutDispEnv(DISPENV *env) {
    disp_env = *env;
    PORT_STUB();
    return env;
}

DRAWENV *SetDefDrawEnv(DRAWENV *env, int x, int y, int w, int h) {
    env->clip.x = (short)x;
    env->clip.y = (short)y;
    env->clip.w = (short)w;
    env->clip.h = (short)h;
    env->ofs[0] = (short)x;
    env->ofs[1] = (short)y;
    env->tw.x = env->tw.y = env->tw.w = env->tw.h = 0;
    env->tpage = 10; /* GetTPage(0, 0, 640, 0) */
    env->dtd = 1;
    env->dfe = h < 289 ? 1 : 0;
    env->isbg = 0;
    env->r0 = env->g0 = env->b0 = 0;
    return env;
}

DISPENV *SetDefDispEnv(DISPENV *env, int x, int y, int w, int h) {
    env->disp.x = (short)x;
    env->disp.y = (short)y;
    env->disp.w = (short)w;
    env->disp.h = (short)h;
    env->screen.x = env->screen.y = env->screen.w = env->screen.h = 0;
    env->isinter = 0;
    env->isrgb24 = 0;
    env->pad0 = env->pad1 = 0;
    return env;
}

/* GP0 0xe1 (draw mode) and 0xe2 (texture window) */
void SetDrawMode(DR_MODE *p, int dfe, int dtd, int tpage, RECT *tw) {
    u_long window = 0;

    if (tw != NULL) {
        window = ((u_long)(((-tw->w) & 0xff) >> 3)) | ((u_long)(((-tw->h) & 0xff) >> 3) << 5) |
                 ((u_long)((tw->x >> 3) & 0x1f) << 10) | ((u_long)((tw->y >> 3) & 0x1f) << 15);
    }
    setlen(p, 2);
    p->code[0] = 0xe1000000 | (dtd ? 0x200 : 0) | (dfe ? 0x400 : 0) | (tpage & 0x9ff);
    p->code[1] = 0xe2000000 | window;
}

void SetDrawTPage(DR_TPAGE *p, int dfe, int dtd, int tpage) {
    setlen(p, 1);
    p->code[0] = 0xe1000000 | (dtd ? 0x200 : 0) | (dfe ? 0x400 : 0) | (tpage & 0x9ff);
}

void SetPolyFT4(POLY_FT4 *p) {
    setPolyFT4(p);
}

void SetSemiTrans(void *p, int abe) {
    setSemiTrans(p, abe);
}

u_short GetClut(int x, int y) {
    return (u_short)getClut(x, y);
}

u_short GetTPage(int tp, int abr, int x, int y) {
    return (u_short)getTPage(tp, abr, x, y);
}

void AddPrim(void *ot, void *p) {
    addPrim(ot, p);
}

void AddPrims(void *ot, void *p0, void *p1) {
    addPrims(ot, p0, p1);
}

/* links ot[n - 1] .. ot[0] back to front, ot[0] ends the list (24-bit links, as the PS1's) */
u_long *ClearOTagR(u_long *ot, int n) {
    int i;

    for (i = n - 1; i > 0; i--) {
        setaddr(&ot[i], &ot[i - 1]);
        setlen(&ot[i], 0);
    }
    if (n > 0) {
        termPrim(&ot[0]);
        setlen(&ot[0], 0);
    }
    return ot;
}
