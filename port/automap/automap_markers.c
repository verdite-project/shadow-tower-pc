/*
 * The automap's markers (port/automap/automap_markers.h, docs/AUTOMAP.md "Markers"): doors and gates (locked or
 * not, as the game holds them now), warps (labelled with the area they lead to), save points, healing points,
 * message stones, items on the ground, people and, with the creatures cheat, creatures.
 *
 * Pure code: the kinds and states below are the decomp's (include/game/world/world_ids.h), copied as numbers.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automap_markers.h"

/* AreaObject.kind */
#define KIND_DOOR 0
#define KIND_MODEL_DOOR 1
#define KIND_SAVE_POINT 14
#define KIND_GATE 50
#define KIND_ITEM_GATE 51
#define KIND_GROUP_GATE 52
#define KIND_PASSAGE 224 /* OBJECT_KIND_SEQUENCE: entering its cell loads params.b[5] (objects_update) */
#define KIND_MESSAGE 225
#define KIND_HEALING 226
#define KIND_WARP 237
#define KIND_WALK_IN_WARP 239
/* params.door.lock */
#define LOCK_FROM_FRONT 251
#define LOCK_FROM_BACK 252
#define LOCK_UNLOCKED 255
#define LOCK_GROUP_FIRST 0xf0
#define LOCK_GROUP_LAST 0xf3
#define KEY_ITEM_BASE 272
/* a door's state */
#define DOOR_OPENING 1
#define DOOR_OPEN 2
#define DOOR_HELD_OPEN 255
/* GroundItem.state */
#define ITEM_FALLING 1
#define ITEM_RESTING 2
#define ITEM_HIDDEN 4
#define ITEM_SCRIPTED 5
/* Creature.state, flags */
#define CREATURE_ACTIVE 1
#define CREATURE_ACTIVE_NEAR 2
#define CREATURE_DYING 5
#define CREATURE_TALKS 0x2000000u

#define TWO_PI 6.2831853f

static const char *name_or(const char *(*get)(int), int id, const char *fallback, char *buf, size_t size) {
    const char *s = get != NULL ? get(id) : NULL;

    if (s != NULL && s[0] != 0) {
        return s;
    }
    snprintf(buf, size, fallback, id);
    return buf;
}

/* a door's or gate's marker and label */
static void door(const PortAutomapThing *t, const AmapNames *names, PortAutomapMarker *m) {
    const char *what = t->kind == KIND_DOOR || t->kind == KIND_MODEL_DOOR ? "Door" : "Gate";
    int open = t->state == DOOR_OPENING || t->state == DOOR_OPEN || t->state == DOOR_HELD_OPEN;
    char buf[64];

    m->kind = t->lock == LOCK_UNLOCKED ? PORT_AUTOMAP_MARK_DOOR : PORT_AUTOMAP_MARK_LOCKED_DOOR;
    /* it spans across the way it faces: facing (x, z) = (-sin h, cos h), so along (cos h, sin h) */
    m->angle = (float)t->yaw * (TWO_PI / 4096.0f);
    /* a door is drawn as a line across its way; a gate as an icon at its place (gates stand in alcoves and side
     * openings, often 512 past their block, and do not swap the blocks: their span is not known) */
    m->length = t->kind == KIND_DOOR || t->kind == KIND_MODEL_DOOR ? AMAP_DOOR_WIDTH : 0.0f;
    if (open) {
        m->flags |= PORT_AUTOMAP_MARK_DONE;
    }
    if (t->kind == KIND_GROUP_GATE) {
        snprintf(m->text, sizeof m->text, "Gate\nOpens and shuts others with it%s", open ? "\nOpen" : "");
        return;
    }
    if (t->lock == LOCK_UNLOCKED) {
        snprintf(m->text, sizeof m->text, "%s%s", what, open ? "\nOpen" : "");
    } else if (t->lock == LOCK_FROM_FRONT || t->lock == LOCK_FROM_BACK) {
        snprintf(m->text, sizeof m->text, "Locked %s\nOpens from one side only (its %s)", t->kind <= 1 ? "door" : "gate",
            t->lock == LOCK_FROM_FRONT ? "front" : "back");
    } else if (t->lock >= LOCK_GROUP_FIRST && t->lock <= LOCK_GROUP_LAST) {
        snprintf(m->text, sizeof m->text, "Locked %s\nOpened from elsewhere", t->kind <= 1 ? "door" : "gate");
    } else if (t->lock >= 0xfe || t->lock + KEY_ITEM_BASE > 313) {
        snprintf(m->text, sizeof m->text, "Locked %s\nNo key opens it", t->kind <= 1 ? "door" : "gate");
    } else {
        snprintf(m->text, sizeof m->text, "Locked %s\nKey: %s", t->kind <= 1 ? "door" : "gate",
            name_or(names->item, t->lock + KEY_ITEM_BASE, "Item %d", buf, sizeof buf));
    }
}

int amap_markers_build(const PortAutomapThing *things, int n, int here, const AmapNames *names, int items_cheat,
    int creatures_cheat, PortAutomapMarker *out, int max) {
    int i, count = 0;

    for (i = 0; i < n && count < max; i++) {
        const PortAutomapThing *t = &things[i];
        PortAutomapMarker *m = &out[count];
        char buf[64];

        memset(m, 0, sizeof *m);
        m->x = (float)t->x;
        m->y = (float)t->y;
        m->z = (float)t->z;
        m->thing = i;
        m->area = -1;
        switch (t->source) {
        case PORT_AUTOMAP_THING_OBJECT:
            switch (t->kind) {
            case KIND_DOOR:
            case KIND_MODEL_DOOR:
            case KIND_GATE:
            case KIND_ITEM_GATE:
            case KIND_GROUP_GATE:
                door(t, names, m);
                break;
            case KIND_WARP:
            case KIND_WALK_IN_WARP:
                m->kind = PORT_AUTOMAP_MARK_EXIT;
                m->area = t->lock;
                snprintf(m->text, sizeof m->text, "To %s\n%s",
                    name_or(names->area, t->lock, "Area %d", buf, sizeof buf),
                    t->kind == KIND_WARP ? "A way out (the event button)" : "A way out (walk in)");
                break;
            case KIND_PASSAGE:
                /* its cell (position >> 12) is where it takes the player: the marker in its middle */
                m->kind = PORT_AUTOMAP_MARK_EXIT;
                m->area = t->lock;
                m->x = (float)((t->x >> 12) * 4096 + 2048);
                m->z = (float)((t->z >> 12) * 4096 + 2048);
                if (t->lock == here) {
                    /* (the area loaded again: a lift or passage to another part of it) */
                    snprintf(m->text, sizeof m->text, "A passage within this area%s",
                        t->arg ? "\n(the event button)" : "");
                    break;
                }
                snprintf(m->text, sizeof m->text, "To %s\n%s",
                    name_or(names->area, t->lock, "Area %d", buf, sizeof buf),
                    t->arg ? "A passage (the event button)" : "A passage");
                break;
            case KIND_SAVE_POINT:
                m->kind = PORT_AUTOMAP_MARK_SAVE;
                snprintf(m->text, sizeof m->text, "Save point");
                break;
            case KIND_HEALING:
                m->kind = PORT_AUTOMAP_MARK_HEALING;
                snprintf(m->text, sizeof m->text, "Healing point\nRestores all HP");
                break;
            case KIND_MESSAGE:
                m->kind = PORT_AUTOMAP_MARK_MESSAGE;
                snprintf(m->text, sizeof m->text, "Message stone\nRead from its front");
                break;
            default:
                continue;
            }
            break;
        case PORT_AUTOMAP_THING_ITEM:
            if (t->state == ITEM_HIDDEN) {
                if (!items_cheat) {
                    continue;
                }
                m->flags |= PORT_AUTOMAP_MARK_FAINT | PORT_AUTOMAP_MARK_CHEAT;
            } else if (t->state != ITEM_RESTING && t->state != ITEM_FALLING && t->state != ITEM_SCRIPTED) {
                continue;
            }
            m->kind = PORT_AUTOMAP_MARK_ITEM;
            snprintf(m->text, sizeof m->text, "%s%s", name_or(names->item, t->kind, "Item %d", buf, sizeof buf),
                t->state == ITEM_HIDDEN ? "\nHidden until its gate opens" : "");
            break;
        case PORT_AUTOMAP_THING_CREATURE: {
            int talks = (t->flags & CREATURE_TALKS) != 0;
            int here = t->state == CREATURE_ACTIVE || t->state == CREATURE_ACTIVE_NEAR || t->state == CREATURE_DYING;

            if (!here || (!talks && !creatures_cheat)) {
                continue;
            }
            m->kind = talks ? PORT_AUTOMAP_MARK_PERSON : PORT_AUTOMAP_MARK_ENEMY;
            if (!talks) {
                m->flags |= PORT_AUTOMAP_MARK_CHEAT;
            }
            if (talks) {
                snprintf(m->text, sizeof m->text, "%s\nSomeone to talk to",
                    t->kind != 0xffff ? name_or(names->creature, t->kind, "Person", buf, sizeof buf) : "Person");
            } else {
                /* the name only once the creature book has it (the plan's N2) */
                const char *name = t->known && t->kind != 0xffff ? name_or(names->creature, t->kind, "Creature", buf,
                                                                       sizeof buf)
                                                                 : "Creature";

                snprintf(m->text, sizeof m->text, "%s\nHP %d / %d%s", name, t->hp, t->max_hp,
                    t->known ? "" : "\nNot in your creature book yet");
            }
            break;
        }
        default:
            continue;
        }
        count++;
    }
    return count;
}

/* the layer of a cell nearest under (or a little over) y, -1 none */
static int floor_near(const PortAutomapPlan *p, long cell, int y, int *dist) {
    const PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
    int n, best = -1, best_d = 0x7fffffff;

    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        int d = l[n].y - y; /* positive: the floor is under it */

        d = d < -600 ? (-600 - d) * 4 + 600 : d < 0 ? -d : d; /* (floors over it count less) */
        if (d < best_d) {
            best_d = d;
            best = n;
        }
    }
    *dist = best_d;
    return best;
}

int amap_markers_place(PortAutomapMarker *list, int n, const PortAutomapPlan *plan, int reveal) {
    int i, kept = 0;

    for (i = 0; i < n; i++) {
        PortAutomapMarker *m = &list[i];
        float cx = m->x, cz = m->z;
        int ci, cj, di, dj, seen = reveal, best_d = 0x7fffffff, floor_y = PORT_AUTOMAP_NO_Y;

        if (plan == NULL || plan->layers == NULL) {
            if (reveal) {
                list[kept++] = *m;
            }
            continue;
        }
        ci = (int)floorf((cx - plan->x0) / PORT_AUTOMAP_CELL);
        cj = (int)floorf((cz - plan->z0) / PORT_AUTOMAP_CELL);
        /* its floor: the nearest within 2 cells, a cell farther counting as 256 more */
        for (dj = -2; dj <= 2; dj++) {
            for (di = -2; di <= 2; di++) {
                int i2 = ci + di, j2 = cj + dj, d, k;
                long cell;

                if (i2 < 0 || j2 < 0 || i2 >= plan->width || j2 >= plan->height) {
                    continue;
                }
                cell = (long)j2 * plan->width + i2;
                k = floor_near(plan, cell, (int)m->y, &d);
                if (k < 0) {
                    continue;
                }
                d += (abs(di) + abs(dj)) * 256;
                if (d < best_d && d < 4000) {
                    best_d = d;
                    floor_y = plan->layers[cell * PORT_AUTOMAP_LAYERS + k].y;
                }
                if (!seen && d < 2400 && (plan->seen[cell] & (1u << k))) {
                    seen = 1;
                }
            }
        }
        if (floor_y != PORT_AUTOMAP_NO_Y) {
            m->y = (float)floor_y;
        }
        if (seen) {
            list[kept++] = *m;
        }
    }
    return kept;
}
