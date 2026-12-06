/*
 * The automap's game side (port/include/port/automap.h, docs/AUTOMAP.md): what the map needs from the game's
 * memory, for the host's poll (port/automap/automap.c) at the vblank, on the host's stack.
 *
 * Read only: nothing here writes game memory, and its own globals (none that matter) are in st_sdk, outside the
 * images a save state holds.
 *
 * Ready means: ST.EXE runs, a main-loop frame ran in the last few vblanks (the area's frame hook: never while an
 * area loads, game/st_overlay.c), and no load is under way or asked for (area_state.loading, request_area). (The
 * overlay installed is not always the area's: the stairwell's areas 40 and 41 run area 0's.) Then vis_records and area_collision_buffer hold the area as it is played
 * (the records with the doors' part swaps, src/game/object/objects_update.c SWAP_RECORDS).
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <game/area/area.h>
#include <game/core/data.h>
#include <game/menu/menu.h>
#include <game/world/vis.h>
#include <game/world/world_ids.h>
#include <port/automap.h>
#include <port/host.h>

extern int port_program_current;            /* game/st_overlay.c */
extern unsigned int port_frame_hook_vblank; /* game/st_overlay.c */

#define FRAME_VBLANKS 6 /* a main-loop frame (3 vblanks at 20 Hz) ran this recently */

void st_automap_read(PortAutomapGame *out) {
    memset(out, 0, sizeof *out);
    out->area = -1;
    out->program = port_program_current;
    if (port_program_current != 3 || port_frame_hook_vblank == 0 ||
        port_vblank_count - port_frame_hook_vblank > FRAME_VBLANKS) {
        return;
    }
    if (area_state.loading != 0 || (area_state.request_area != 0xff && area_state.request_area != area_state.area)) {
        return;
    }
    out->ready = 1;
    out->area = area_state.area;
    out->records = (const unsigned char *)vis_records;
    out->collision = (const unsigned char *)area_collision_buffer;
    out->collision_size = 0x9800; /* (bss_heap_arena.c: u_long area_collision_buffer[0x9800 / 4]) */
    out->position[0] = viewer.position.vx;
    out->position[1] = viewer.position.vy;
    out->position[2] = viewer.position.vz;
    out->heading = viewer.view_rot.vy;
    out->block = viewer.block;
}

/* ---- The markers' sources --------------------------------------------------------------------------------------- */

/* the object kinds the map marks (port/automap/automap_markers.c) */
static int object_marked(int kind) {
    switch (kind) {
    case OBJECT_KIND_DOOR:
    case OBJECT_KIND_MODEL_DOOR:
    case OBJECT_KIND_SAVE_POINT:
    case OBJECT_KIND_GATE:
    case OBJECT_KIND_ITEM_GATE:
    case OBJECT_KIND_GROUP_GATE:
    case OBJECT_KIND_SEQUENCE:
    case OBJECT_KIND_MESSAGE:
    case OBJECT_KIND_HEALING:
    case OBJECT_KIND_WARP:
    case OBJECT_KIND_WALK_IN_WARP:
        return 1;
    default:
        return 0;
    }
}

static int book_has(unsigned int kind) {
    return kind < 160 && (game_progress.creature_kind_bits[0][kind >> 5] & (1u << (kind & 31))) != 0;
}

int st_automap_read_things(PortAutomapThing *out, int max) {
    int i, n = 0;

    /* table B: the objects (objects_load: an entry per record of the area file; type 0xffff removed) */
    for (i = 0; i < 240 && n < max; i++) {
        const AreaObject *e = &vis_table_b.entries[i];
        PortAutomapThing *t;
        int kind;

        /* the kind of its type record, as player_examine reads it: objects_load leaves the entry's own kind at
         * NONE for the kinds it hands to the area's load_object hook (a healing point, 226, among them) */
        if (e->type == 0xffff || e->type >= 332) {
            continue;
        }
        kind = vis_table_b.types[e->type].kind;
        if (!object_marked(kind)) {
            continue;
        }
        t = &out[n++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_OBJECT;
        t->index = (unsigned char)i;
        t->kind = (unsigned short)kind;
        t->x = e->position.vx;
        t->y = e->position.vy;
        t->z = e->position.vz;
        t->yaw = e->rotation.vy & 0xfff;
        t->state = e->state;
        t->lock = kind == OBJECT_KIND_WARP || kind == OBJECT_KIND_WALK_IN_WARP ? e->params.b[0]
                  : kind == OBJECT_KIND_SEQUENCE                              ? e->params.b[5]
                                                                              : e->params.door.lock;
        /* a passage (objects_update): with params.b[0..2] set it is started with the event button */
        t->arg = kind == OBJECT_KIND_SEQUENCE && (e->params.words[0] & 0xffffff) != 0xffffff;
    }
    /* table C: the ground items (0-31 the area's, 32-63 drops); NONE and PICKED_UP are not on the ground */
    for (i = 0; i < 64 && n < max; i++) {
        const GroundItem *g = &vis_table_c.entries[i];
        PortAutomapThing *t;

        if (g->state == GROUND_ITEM_NONE || g->state == GROUND_ITEM_PICKED_UP) {
            continue;
        }
        t = &out[n++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_ITEM;
        t->index = (unsigned char)i;
        t->kind = g->item;
        t->x = g->position.vx;
        t->y = g->position.vy;
        t->z = g->position.vz;
        t->yaw = g->rotation.vy & 0xfff;
        t->state = g->state;
    }
    /* table A: the creatures (0xff in spawn_chance: a free entry; GONE: killed for good) */
    for (i = 0; i < 64 && n < max; i++) {
        const Creature *c = &vis_table_a.entries[i];
        const CreatureType *type;
        PortAutomapThing *t;

        if (c->spawn_chance == 0xff || c->state == CREATURE_STATE_GONE || c->type >= 16) {
            continue;
        }
        type = &vis_table_a.types[c->type];
        t = &out[n++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_CREATURE;
        t->index = (unsigned char)i;
        t->kind = type->kind;
        t->x = c->position.vx;
        t->y = c->position.vy;
        t->z = c->position.vz;
        t->yaw = c->rotation.vy & 0xfff;
        t->state = c->state;
        t->flags = c->flags;
        t->hp = c->hp;
        t->max_hp = type->max_hp;
        t->known = book_has(type->kind);
    }
    return n;
}

/* An area's objects off the disc (FDAT.T member area * 10 + 3, as game/st_teleport.c reads it: a chain of
 * [u32 size][data] chunks; the third holds the area's own object types from 300 on, the fourth the 240 object
 * records of 24 bytes). As each would be when the area is loaded with nothing opened yet. */
static unsigned int le32(const u8 *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24;
}

int st_automap_disc_things(int area, PortAutomapThing *out, int max) {
    static u8 buf[256 * 1024];
    int size = st_fdat_read_member(area * 10 + 3, buf, sizeof buf);
    unsigned int at = 0;
    const u8 *types = NULL, *rec;
    int chunk, r, n = 0;

    if (size < 0) {
        return -1;
    }
    for (chunk = 0; chunk < 3; chunk++) {
        if (at + 4 > (unsigned int)size) {
            return -1;
        }
        if (chunk == 2) {
            types = buf + at + 4;
        }
        at += le32(buf + at) + 4;
    }
    if (at + 4 + 240 * 24 > (unsigned int)size) {
        return -1;
    }
    rec = buf + at + 4;
    for (r = 0; r < 240 && n < max; r++, rec += 24) {
        unsigned int type = rec[4] | rec[5] << 8;
        int kind;
        PortAutomapThing *t;

        if (type == 0xffff) {
            continue;
        }
        kind = type < 300 ? vis_table_b.types[type].kind : type < 332 ? types[(type - 300) * 24] : -1;
        if (!object_marked(kind)) {
            continue;
        }
        t = &out[n++];
        memset(t, 0, sizeof *t);
        t->source = PORT_AUTOMAP_THING_OBJECT;
        t->index = (unsigned char)r;
        t->kind = (unsigned short)kind;
        t->x = rec[0] * 4096 + (s16)(rec[8] | rec[9] << 8);
        t->y = rec[1] * 4096 + (s16)(rec[10] | rec[11] << 8);
        t->z = rec[2] * 4096 + (s16)(rec[12] | rec[13] << 8);
        t->yaw = (rec[6] | rec[7] << 8) & 0xfff;
        t->lock = kind == OBJECT_KIND_WARP || kind == OBJECT_KIND_WALK_IN_WARP ? rec[16]
                  : kind == OBJECT_KIND_SEQUENCE                              ? rec[21]
                                                                              : rec[23];
        if (kind == OBJECT_KIND_SEQUENCE) {
            /* (objects_load moves a passage's point to its cell's corner) */
            t->x += 2048;
            t->z += 2048;
            t->arg = (rec[16] & rec[17] & rec[18]) != 0xff;
        }
    }
    return n;
}
