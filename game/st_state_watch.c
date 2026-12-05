/*
 * The state capture for the M0 comparison with PCSX-Redux
 * (tools/state-compare/README.md): each main-loop frame, every watched value
 * (st_state_watch.inc, generated from tools/state-compare/watch_spec.py) is
 * read by member offset in the port's own layout, adjusted by its kind, and
 * hashed per entity (one hash per group, or per array entry). PCSX-Redux's
 * side (tools/state-compare/state.lua) reads the same values at their retail
 * addresses and hashes them the same way.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <game/core/data.h>
#include <game/cd/cd.h>
#include <game/world/vis.h>
#include <game/effect/effect.h>
#include <game/gfx/gfx.h>
#include <game/input/pad.h>
#include <game/world/lighting.h>
#include <game/menu/menu.h>
#include <port/host.h>
#include <port/replay.h>

typedef struct {
    u32 off; /* from the entity's start */
    u8 size;
    u8 kind;
    u16 run; /* this many values of `size` bytes from `off` */
} WatchLeaf;

typedef struct {
    const char *name;
    const u8 *base; /* NULL: specials */
    int count; /* entities */
    u32 stride;
    int first; /* its leaves */
    int n;
} WatchGroup;

enum { KIND_RAW, KIND_REL, KIND_TICK, KIND_RAND, KIND_PLAY_TIME, KIND_SOUND_TICK };

#include "st_state_watch.inc"

/* AreaObject.kind, at +5 in both layouts; sound sources keep a tick in kind_data */
KF_LAYOUT(AreaObjectKindAt5, offsetof(AreaObject, kind) == 5);
#define OBJECT_KIND_SOUND_RECT 31
#define OBJECT_KIND_SOUND_SOURCE 236
#define OBJECT_KIND_NONE 255 /* a freed slot keeps whatever its last kind left there (a tick or not) */

static u32 values[WATCH_VALUE_COUNT];
static u32 bases[WATCH_VALUE_COUNT];
static u32 hashes[WATCH_HASH_COUNT];
static int started;
static int session_first; /* the next capture is an ST.EXE session's frame 0 */
static u32 frame;
static u32 vblank0;
static u32 tick0;

static u32 read_leaf(const u8 *p, int size) {
    switch (size) {
    case 1:
        return p[0];
    case 2:
        return (u32)p[0] | (u32)p[1] << 8;
    default:
        return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
    }
}

static void begin(void) {
    const char *names[WATCH_GROUP_COUNT];
    int counts[WATCH_GROUP_COUNT];
    int g;

    for (g = 0; g < WATCH_GROUP_COUNT; g++) {
        names[g] = watch_groups[g].name;
        counts[g] = watch_groups[g].count;
    }
    port_state_header(WATCH_GROUP_COUNT, names, counts, WATCH_VALUE_COUNT);
    started = 1;
}

void port_state_new_session(void) {
    session_first = 1;
}

void port_state_capture(void) {
    int g, e, l, r;
    int v = 0;
    int h = 0;

    int first = !started || session_first;

    port_input_sync(port_vblank_count);
    if (!port_state_enabled()) {
        return;
    }
    if (!started) {
        begin();
    }
    /* each ST.EXE session counts its vblanks and takes its rel/tick values from its own frame 0,
     * as state.lua does */
    if (first) {
        session_first = 0;
        vblank0 = port_vblank_count;
        tick0 = cd_state.vsync_count;
        port_log("[state] frame %u: session frame 0, vblank %u, vsync_count %d\n", frame, vblank0, (int)tick0);
    }
    for (g = 0; g < WATCH_GROUP_COUNT; g++) {
        const WatchGroup *grp = &watch_groups[g];

        for (e = 0; e < grp->count; e++) {
            const u8 *ent = grp->base != NULL ? grp->base + (u32)e * grp->stride : NULL;
            u32 hash = 2166136261u;

            for (l = 0; l < grp->n; l++) {
                const WatchLeaf *leaf = &watch_leaves[grp->first + l];

                for (r = 0; r < leaf->run; r++, v++) {
                    u32 x = 0;
                    int kind = leaf->kind;

                    switch (kind) {
                    case KIND_RAND:
                        x = port_rand_state();
                        break;
                    case KIND_PLAY_TIME:
                        x = (u32)viewer.play_seconds * 60 + viewer.play_frames;
                        kind = KIND_REL;
                        break;
                    default:
                        x = read_leaf(ent + leaf->off + (u32)r * leaf->size, leaf->size);
                        break;
                    }
                    if (kind == KIND_SOUND_TICK && ent[5] == OBJECT_KIND_NONE) {
                        x = 0;
                        kind = KIND_RAW;
                    }
                    if (kind == KIND_SOUND_TICK) {
                        kind = ent[5] == OBJECT_KIND_SOUND_RECT || ent[5] == OBJECT_KIND_SOUND_SOURCE ? KIND_TICK
                                                                                                      : KIND_RAW;
                    }
                    if (kind == KIND_REL) {
                        if (first) {
                            bases[v] = x;
                        }
                        x -= bases[v];
                    } else if (kind == KIND_TICK && x != 0 && x != 0xffffffffu) {
                        x -= tick0;
                    }
                    values[v] = x;
                    hash = (hash ^ x) * 16777619u;
                }
            }
            hashes[h++] = hash;
        }
    }
    port_state_write(frame, port_vblank_count - vblank0, hashes, h, values, v);
    frame++;
}

/* --poke (port/platform/input.c): a byte of a watched group's entity, by the port's offset; only
 * inside a watched leaf, so a schedule writes nothing the comparison does not see */
static int same_name(const char *a, const char *b) {
    while (*a != 0 && *a == *b) {
        a++, b++;
    }
    return *a == *b;
}

int port_watch_poke(const char *group, int entity, unsigned int offset, unsigned int value) {
    int g;
    int l;

    for (g = 0; g < WATCH_GROUP_COUNT; g++) {
        const WatchGroup *grp = &watch_groups[g];

        if (!same_name(grp->name, group) || grp->base == NULL || entity < 0 || entity >= grp->count) {
            continue;
        }
        for (l = 0; l < grp->n; l++) {
            const WatchLeaf *leaf = &watch_leaves[grp->first + l];

            if (offset >= leaf->off && offset < leaf->off + (u32)leaf->size * leaf->run) {
                ((u8 *)grp->base)[(u32)entity * grp->stride + offset] = (u8)value;
                return 0;
            }
        }
    }
    return -1;
}
