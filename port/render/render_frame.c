/*
 * Frame records (port/render/render.h, port/include/port/render_record.h): a ring of three, the
 * one being built and the two newest closed ones, which the pictures draw (and, from M2h,
 * interpolate between). Also the frame hooks and LIBGPU's observations.
 *
 * Everything the game side calls here runs on the game's stack and does the same work whatever
 * renderer is selected (docs/M2_CORE.md "Hooks"): plain copies into host memory, no allocation
 * after the first record, no library calls, no clock reads. Time is stamped on the host's stack
 * (render_records_stamp, from the platform's vblank).
 */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/render_hooks.h>
#include "render.h"
#include "vram_store.h"

#define RING 3
#define VRAM_WORDS ((size_t)VRAM_STORE_W * VRAM_STORE_H)

static RFrame *ring[RING];
/* M2e: the saved screen (a copy of the newest record at gfx_store_screen's StoreImage) */
static RFrame *saved;
static r_u32 saved_id;
static const void *saved_ptr; /* where the game stored it (the backdrop loads it back from there) */
static int saved_lost;        /* the records were reset (a save state loaded) since it was saved */
/* M2e: the frame operation of the record being built (R_BASE_*; -1 none yet: nothing cleared the
 * buffer, so it is drawn over the last picture), set by PutDrawEnv and the transfers */
static int pend_base = -1;
static r_u8 pend_rgb[3];
static int pend_rect[4];
static int pend_clip_empty;
static unsigned int draw_mode = 0xe1000000u; /* the E1h word of the last PutDrawEnv */
/* the last two distinct drawing areas (the two frame buffers); before the first PutDrawEnv (a run
 * that starts from a save state), the game's own two */
static int areas[2][4] = { { 0, 0, 320, 240 }, { 0, 240, 320, 240 } };
static int area_count = 2;
static r_u32 tex_gen;        /* texture transfers so far */
static r_u32 vram_serial;
/* the 3D drawers' packet ranges in the open record (sorted by address while `ranges_sorted`) */
#define RANGES 4096
static const unsigned char *range_lo[RANGES], *range_hi[RANGES];
static unsigned char range_hands[RANGES];
static int range_count, ranges_sorted = 1;
/* AddPrims: the OT entry ot2 was linked into, and ot2's entries */
static const void *link_ot0, *link_ot2_lo, *link_ot2_hi;
/* port_hook_frame_draw closed a record whose table DrawOTag walks next */
static int walk_pending;
static int walk_reopened;
static int building = -1;   /* the record open between frame_begin and frame_draw, or -1 */
static int latest = -1, previous = -1;
static r_u32 closed_count;
static int need_stamp;       /* records closed since the last stamp */
/* the drawing environment and display, as LIBGPU last set them (kept across records) */
static int screen_w = 320, screen_h = 240;
static RProjection proj = { 300.0f, 160.0f, 120.0f };
static int disp_x, disp_y, disp_w, disp_h, disp_rgb24;
static int draw_ofs_x, draw_ofs_y; /* the drawing offset (the buffer drawn into) */
/* the record whose picture LIBGPU's display shows: the latest closed one when PutDispEnv was called (the
 * game flips before it draws the next tick: gfx_end_frame) */
static r_u32 shown_index;
static int shown_valid;

static RFrame *frame_new(void) {
    RFrame *f = calloc(1, sizeof *f);

    if (f == NULL || (f->arena = malloc(RENDER_RECORD_BYTES)) == NULL ||
            (f->vram = malloc(VRAM_WORDS * sizeof *f->vram)) == NULL) {
        port_exit(1, "out of memory for the renderer's frame records");
    }
    return f;
}

/* the ring is allocated by the host before the game starts (main.c): an allocation on the game's
 * stack would happen at a different moment in a run that loaded a save state */
void render_records_init(void) {
    int i;

    if (ring[0] != NULL) {
        return;
    }
    for (i = 0; i < RING; i++) {
        ring[i] = frame_new();
    }
    saved = frame_new();
}

static void frame_open(int i) {
    RFrame *f = ring[i];

    building = i;
    f->index = closed_count;
    f->vblank_open = port_vblank_count;
    f->vblank_close = 0;
    f->tick_ns = 0;
    f->screen_w = screen_w;
    f->screen_h = screen_h;
    f->proj = proj;
    f->fog.on = 0;
    f->chunk_count = 0;
    f->dropped = 0;
    f->used = 0;
    f->pair_built = 0;
    f->vram_valid = 0;
    range_count = 0;
    ranges_sorted = 1;
}

static void frame_close(void) {
    RFrame *f = ring[building];

    f->vblank_close = port_vblank_count;
    f->screen_w = screen_w; /* the environment the picture was drawn in */
    f->screen_h = screen_h;
    f->disp_x = disp_x;
    f->disp_y = disp_y;
    f->disp_w = disp_w;
    f->disp_h = disp_h;
    f->disp_rgb24 = disp_rgb24;
    f->draw_ofs_x = draw_ofs_x; /* gfx_flip put the environment of the buffer this tick is drawn into */
    f->draw_ofs_y = draw_ofs_y;
    f->base = pend_base < 0 ? R_BASE_KEEP : pend_base;
    f->base_rgb[0] = pend_rgb[0];
    f->base_rgb[1] = pend_rgb[1];
    f->base_rgb[2] = pend_rgb[2];
    f->base_rect[0] = pend_rect[0];
    f->base_rect[1] = pend_rect[1];
    f->base_rect[2] = pend_rect[2];
    f->base_rect[3] = pend_rect[3];
    f->clip_empty = (r_u8)pend_clip_empty;
    f->saved_id = saved_id;
    f->tex_gen = tex_gen;
    pend_base = -1;
    pend_clip_empty = 0;
    previous = latest;
    latest = building;
    building = -1;
    closed_count++;
    need_stamp = 1;
}

void port_hook_frame_begin(void) {
    int i;

    if (ring[0] == NULL) {
        return; /* (a test program without records) */
    }
    /* the slot that is neither the latest nor the previous */
    for (i = 0; i < RING; i++) {
        if (i != latest && i != previous) {
            break;
        }
    }
    walk_pending = 0;
    frame_open(i);
}

void port_hook_frame_draw(void) {
    if (building < 0) {
        return;
    }
    frame_close();
    walk_pending = 1; /* DrawOTag adds the table's 2D next (render_rec_ot) */
}

/* ---- M2e: the ordering-table walk's record, the 3D packet ranges ------------------------------- */

int render_walk_open(int *own) {
    int i;

    *own = 0;
    if (ring[0] == NULL) {
        return 0;
    }
    if (walk_pending && latest >= 0 && building < 0) {
        /* gfx_draw_ot: the record port_hook_frame_draw closed just before (nothing has drawn it yet:
         * the host draws only at a vblank) */
        walk_pending = 0;
        walk_reopened = 1;
        building = latest;
        ring[latest]->pair_built = 0;
        return 1;
    }
    walk_pending = 0;
    if (building >= 0) {
        return 1; /* (a table drawn inside an open record: its 2D joins it) */
    }
    for (i = 0; i < RING; i++) {
        if (i != latest && i != previous) {
            break;
        }
    }
    frame_open(i);
    *own = 1;
    return 1;
}

void render_walk_close(int own) {
    if (walk_reopened) {
        walk_reopened = 0;
        building = -1;
    } else if (own && building >= 0) {
        frame_close();
    }
    range_count = 0;
}

void render_rec_3d_begin(const void *cursor, int hands) {
    if (building < 0 || range_count >= RANGES) {
        return;
    }
    if (range_count > 0 && (const unsigned char *)cursor < range_lo[range_count - 1]) {
        ranges_sorted = 0;
    }
    range_lo[range_count] = range_hi[range_count] = (const unsigned char *)cursor;
    range_hands[range_count] = (unsigned char)(hands != 0);
    range_count++;
}

void render_rec_3d_end(const void *cursor) {
    if (building < 0 || range_count == 0) {
        return;
    }
    if ((const unsigned char *)cursor > range_hi[range_count - 1]) {
        range_hi[range_count - 1] = (const unsigned char *)cursor;
    }
}

int render_3d_owner(const void *pv) {
    const unsigned char *p = pv;
    int lo = 0, hi = range_count - 1, i;

    if (!ranges_sorted) {
        for (i = 0; i < range_count; i++) {
            if (p >= range_lo[i] && p < range_hi[i]) {
                return range_hands[i] ? 2 : 1;
            }
        }
        return 0;
    }
    /* the last range starting at or below p */
    while (lo <= hi) {
        int mid = (lo + hi) / 2;

        if (range_lo[mid] <= p) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    for (i = hi; i >= 0 && i >= hi - 2; i--) { /* (empty ranges share a start) */
        if (p >= range_lo[i] && p < range_hi[i]) {
            return range_hands[i] ? 2 : 1;
        }
    }
    return 0;
}

void render_note_add_prims(const void *ot, const void *p0, const void *p1) {
    link_ot0 = ot;
    link_ot2_hi = p0;
    link_ot2_lo = p1;
}

void render_ot_links(const void **ot0, const void **ot2_lo, const void **ot2_hi) {
    *ot0 = link_ot0;
    *ot2_lo = link_ot2_lo;
    *ot2_hi = link_ot2_hi;
}

unsigned int render_draw_mode(void) {
    return draw_mode;
}

void *render_rec_alloc(RenderEmitterId emitter, RId id, r_u32 size) {
    RFrame *f;
    RChunk *c;
    r_u32 need;

    if (building < 0 || (unsigned)emitter >= R_EMIT_COUNT) {
        return NULL;
    }
    f = ring[building];
    need = (r_u32)sizeof(RChunk) + ((size + 7u) & ~7u);
    if (f->chunk_count >= RENDER_RECORD_CHUNKS || f->used + need > RENDER_RECORD_BYTES) {
        f->dropped++;
        return NULL;
    }
    c = (RChunk *)(void *)(f->arena + f->used);
    c->id = id;
    c->size = size;
    c->emitter = (r_u16)emitter;
    c->path = (r_u16)render_emitters[emitter].path;
    c->seq = f->chunk_count;
    c->pad = 0;
    f->offsets[f->chunk_count++] = f->used;
    f->used += need;
    return c + 1;
}

void render_rec_prim(RId id, const RPrim *p) {
    RPrim *d = render_rec_alloc(R_EMIT_PRIM, id, (r_u32)sizeof *p);

    if (d != NULL) {
        *d = *p;
    }
}

void render_rec_screen(int w, int h) {
    screen_w = w;
    screen_h = h;
    if (building >= 0) {
        ring[building]->screen_w = w;
        ring[building]->screen_h = h;
    }
}

void render_rec_projection(const RProjection *p) {
    proj = *p;
    if (building >= 0) {
        ring[building]->proj = *p;
    }
}

void render_rec_fog(const RFog *f) {
    if (building >= 0) {
        ring[building]->fog = *f;
    }
}

r_u32 render_rec_seq(void) {
    return building >= 0 ? ring[building]->chunk_count : 0;
}

/* LIBGPU's PutDrawEnv: the logical screen is the drawing area's size (320x240, or 640x240 on the
 * four high-resolution menu pages) */
void render_note_draw_env(int clip_x, int clip_y, int clip_w, int clip_h, int ofs_x, int ofs_y, unsigned int e1,
    int isbg, int r, int g, int b) {
    draw_ofs_x = ofs_x;
    draw_ofs_y = ofs_y;
    draw_mode = e1;
    if (clip_w > 0 && clip_h > 0) {
        int k = area_count > 0 && areas[0][0] == clip_x && areas[0][1] == clip_y && areas[0][2] == clip_w &&
                areas[0][3] == clip_h;

        screen_w = clip_w;
        screen_h = clip_h;
        if (!k) {
            /* the two frame buffers, the newest first */
            areas[1][0] = areas[0][0];
            areas[1][1] = areas[0][1];
            areas[1][2] = areas[0][2];
            areas[1][3] = areas[0][3];
            areas[0][0] = clip_x;
            areas[0][1] = clip_y;
            areas[0][2] = clip_w;
            areas[0][3] = clip_h;
        }
        if (isbg) {
            pend_base = R_BASE_CLEAR;
            pend_rgb[0] = (r_u8)r;
            pend_rgb[1] = (r_u8)g;
            pend_rgb[2] = (r_u8)b;
        }
    } else {
        pend_clip_empty = 1; /* nothing is drawn (the post-menu frame) */
    }
}

/* the share of drawing area `a` the rectangle covers, in 1/256 */
static int area_cover(const int a[4], int x, int y, int w, int h) {
    int x0 = x > a[0] ? x : a[0], y0 = y > a[1] ? y : a[1];
    int x1 = x + w < a[0] + a[2] ? x + w : a[0] + a[2], y1 = y + h < a[1] + a[3] ? y + h : a[1] + a[3];
    long in = x1 > x0 && y1 > y0 ? (long)(x1 - x0) * (y1 - y0) : 0;

    return (int)(in * 256 / ((long)a[2] * a[3]));
}

static long area_overlap(const int a[4], int x, int y, int w, int h) {
    int x0 = x > a[0] ? x : a[0], y0 = y > a[1] ? y : a[1];
    int x1 = x + w < a[0] + a[2] ? x + w : a[0] + a[2], y1 = y + h < a[1] + a[3] ? y + h : a[1] + a[3];

    return x1 > x0 && y1 > y0 ? (long)(x1 - x0) * (y1 - y0) : 0;
}

/* the frame buffer (one of the two drawing areas) the rectangle mostly covers, or -1 */
static int frame_buffer_at(int x, int y, int w, int h) {
    int i;

    for (i = 0; i < area_count; i++) {
        if (area_cover(areas[i], x, y, w, h) >= 128) {
            return i;
        }
    }
    return -1;
}

/* a closed record that has not seen a texture transfer since it closed keeps a copy of VRAM as it
 * was: its pictures are drawn with it (the next area's textures loading under the last picture) */
static void keep_vram(RFrame *f) {
    if (f != NULL && !f->vram_valid && f->tex_gen == tex_gen) {
        memcpy(f->vram, vram_store, VRAM_WORDS * sizeof *f->vram);
        f->vram_valid = 1;
        f->vram_serial = ++vram_serial;
    }
}

void render_note_vram_write(int kind, int x, int y, int w, int h, const void *src, int sx, int sy) {
    long area = (long)w * h, in = 0;
    int fb, i;

    if (ring[0] == NULL || w <= 0 || h <= 0) {
        return;
    }
    for (i = 0; i < area_count; i++) {
        in += area_overlap(areas[i], x, y, w, h);
    }
    if (in < area) {
        /* textures (anything outside the frame buffers) */
        keep_vram(latest >= 0 ? ring[latest] : NULL);
        keep_vram(previous >= 0 ? ring[previous] : NULL);
        tex_gen++;
    }
    fb = frame_buffer_at(x, y, w, h);
    if (fb < 0) {
        return;
    }
    if (kind == R_VRAM_LOAD && saved_ptr != NULL && src == saved_ptr) {
        pend_base = R_BASE_SNAPSHOT; /* the saved screen back into the buffer: the menus' backdrop */
        return;
    }
    if (kind == R_VRAM_MOVE && frame_buffer_at(sx, sy, w, h) >= 0 && pend_base != R_BASE_VRAM) {
        /* the shown picture copied into the buffer (the frame kept after a menu closes) */
        pend_base = R_BASE_KEEP;
        return;
    }
    pend_base = R_BASE_VRAM; /* a picture in the frame buffer: the "Now Loading" picture */
    pend_rect[0] = areas[fb][0];
    pend_rect[1] = areas[fb][1];
    pend_rect[2] = areas[fb][2];
    pend_rect[3] = areas[fb][3];
}

void render_note_store_image(int x, int y, int w, int h, const void *dst) {
    const RFrame *f = latest >= 0 ? ring[latest] : NULL;

    if (ring[0] == NULL || frame_buffer_at(x, y, w, h) < 0) {
        return;
    }
    /* gfx_store_screen: the newest picture (drawn into the buffer it stores) is the saved screen */
    saved_ptr = dst;
    saved_id++;
    saved_lost = 0;
    if (f != NULL) {
        unsigned char *arena = saved->arena;
        unsigned short *vram = saved->vram;
        r_u32 *slots = saved->pair_slots, cap = saved->pair_cap;

        memcpy(saved, f, offsetof(RFrame, offsets));
        memcpy(saved->offsets, f->offsets, f->chunk_count * sizeof f->offsets[0]);
        memcpy(arena, f->arena, f->used);
        memcpy(vram, f->vram_valid ? f->vram : vram_store, VRAM_WORDS * sizeof *vram);
        saved->arena = arena;
        saved->vram = vram;
        saved->vram_valid = 1;
        saved->vram_serial = ++vram_serial;
        saved->pair_slots = slots;
        saved->pair_cap = cap;
        saved->pair_built = 0;
    } else {
        saved->chunk_count = 0;
        saved->used = 0;
        saved->base = R_BASE_CLEAR;
        saved->base_rgb[0] = saved->base_rgb[1] = saved->base_rgb[2] = 0;
        saved->clip_empty = 0;
        saved->vram_valid = 0;
    }
}

const RFrame *render_saved(r_u32 *id) {
    *id = saved_id;
    return saved_id != 0 && !saved_lost ? saved : NULL;
}

void render_note_display(int x, int y, int w, int h, int rgb24) {
    disp_x = x;
    disp_y = y;
    disp_w = w;
    disp_h = h;
    disp_rgb24 = rgb24;
    if (ring[0] != NULL && building < 0 && pend_base == R_BASE_VRAM) {
        /* a picture placed in the frame buffer and shown with no tick drawn (the loading screen as
         * ST.EXE starts): a record of its own, so that the picture shown is it */
        int i;

        for (i = 0; i < RING; i++) {
            if (i != latest && i != previous) {
                break;
            }
        }
        walk_pending = 0;
        frame_open(i);
        frame_close();
    }
    if (latest >= 0 && ring[latest]->base == R_BASE_VRAM) {
        /* a picture placed in the frame buffer is what the display shows: the display's rectangle (the
         * drawing areas may still be the 640-wide menu pages' when the 320-wide loading picture goes
         * in, or the other way round) */
        RFrame *f = ring[latest];

        if (building >= 0 && pend_base == R_BASE_VRAM) {
            f->vram_valid = 0; /* the frame buffer changed since it closed: shown as it is now */
        }
        if (f->chunk_count == 0) {
            f->base_rect[0] = x;
            f->base_rect[1] = y;
        }
        if (f->chunk_count == 0 || f->base_rect[2] != w || f->base_rect[3] != h) {
            f->base_rect[2] = w;
            f->base_rect[3] = h;
            f->screen_w = w;
            f->screen_h = h;
        }
    }
    if (latest >= 0) {
        shown_index = ring[latest]->index;
        shown_valid = 1;
    }
}

/* ---- host side -------------------------------------------------------------------------------- */

const RFrame *render_latest(void) {
    return latest >= 0 ? ring[latest] : NULL;
}

const RFrame *render_previous(void) {
    return previous >= 0 ? ring[previous] : NULL;
}

const RFrame *render_displayed(void) {
    if (shown_valid) {
        if (latest >= 0 && ring[latest]->index == shown_index) {
            return ring[latest];
        }
        if (previous >= 0 && ring[previous]->index == shown_index) {
            return ring[previous];
        }
    }
    return render_latest();
}

r_u32 render_records_closed(void) {
    return closed_count;
}

void render_records_reset(void) {
    latest = previous = -1;
    building = -1;
    walk_pending = walk_reopened = 0;
    saved_lost = saved_id != 0; /* (a state loaded in a menu: its saved screen is not ours; black) */
    pend_base = -1;
    pend_clip_empty = 0;
    range_count = 0;
    shown_valid = 0;
    need_stamp = 0;
}

void render_records_stamp(uint64_t now_ns) {
    if (!need_stamp) {
        return;
    }
    need_stamp = 0;
    if (latest >= 0 && ring[latest]->tick_ns == 0) {
        ring[latest]->tick_ns = now_ns ? now_ns : 1;
    }
}

float render_tick_factor(uint64_t prev_ns, uint64_t latest_ns, uint64_t now_ns, uint64_t max_gap_ns) {
    double t;

    if (prev_ns == 0 || latest_ns == 0 || latest_ns <= prev_ns || latest_ns - prev_ns > max_gap_ns) {
        return 1.0f;
    }
    if (now_ns <= latest_ns) {
        return 0.0f;
    }
    t = (double)(now_ns - latest_ns) / (double)(latest_ns - prev_ns);
    return t > 1.0 ? 1.0f : (float)t;
}

static r_u32 pair_hash(int emitter, RId id) {
    uint64_t h = (id ^ ((uint64_t)emitter << 48)) * 0x9e3779b97f4a7c15ull;

    return (r_u32)(h ^ (h >> 32));
}

const RChunk *render_find_pair(const RFrame *cf, int emitter, RId id) {
    RFrame *f = (RFrame *)cf;
    r_u32 i, mask;

    if (f == NULL || id == 0) {
        return NULL;
    }
    if (!f->pair_built) {
        r_u32 cap = 1024;

        while (cap < f->chunk_count * 2) {
            cap *= 2;
        }
        if (cap > f->pair_cap) {
            free(f->pair_slots);
            f->pair_slots = malloc(cap * sizeof *f->pair_slots);
            if (f->pair_slots == NULL) {
                f->pair_cap = 0;
                return NULL;
            }
            f->pair_cap = cap;
        }
        memset(f->pair_slots, 0xff, f->pair_cap * sizeof *f->pair_slots);
        mask = f->pair_cap - 1;
        for (i = 0; i < f->chunk_count; i++) {
            const RChunk *c = render_chunk(f, i);
            r_u32 s;

            if (c->id == 0) {
                continue;
            }
            for (s = pair_hash(c->emitter, c->id) & mask; f->pair_slots[s] != 0xffffffffu; s = (s + 1) & mask) {
            }
            f->pair_slots[s] = i; /* a repeated identity: the first wins (lookups stop at it) */
        }
        f->pair_built = 1;
    }
    mask = f->pair_cap - 1;
    for (i = pair_hash(emitter, id) & mask; f->pair_slots[i] != 0xffffffffu; i = (i + 1) & mask) {
        const RChunk *c = render_chunk(f, f->pair_slots[i]);

        if (c->id == id && c->emitter == emitter) {
            return c;
        }
    }
    return NULL;
}
