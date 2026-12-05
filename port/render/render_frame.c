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
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/render_hooks.h>
#include "render.h"

#define RING 3

static RFrame *ring[RING];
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

    if (f == NULL || (f->arena = malloc(RENDER_RECORD_BYTES)) == NULL) {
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
}

void port_hook_frame_begin(void) {
    RFrame *f;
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
    building = i;
    f = ring[i];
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
}

void port_hook_frame_draw(void) {
    RFrame *f;

    if (building < 0) {
        return;
    }
    f = ring[building];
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
    previous = latest;
    latest = building;
    building = -1;
    closed_count++;
    need_stamp = 1;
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
void render_note_draw_env(int clip_x, int clip_y, int clip_w, int clip_h, int ofs_x, int ofs_y) {
    (void)clip_x;
    (void)clip_y;
    draw_ofs_x = ofs_x;
    draw_ofs_y = ofs_y;
    if (clip_w > 0 && clip_h > 0) {
        screen_w = clip_w;
        screen_h = clip_h;
    }
}

void render_note_display(int x, int y, int w, int h, int rgb24) {
    disp_x = x;
    disp_y = y;
    disp_w = w;
    disp_h = h;
    disp_rgb24 = rgb24;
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
