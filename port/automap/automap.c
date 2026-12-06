/*
 * The automap's host side (port/include/port/automap.h, docs/AUTOMAP.md): the per-vblank poll and the area dump.
 *
 * Runs on the host's stack at the end of each vblank (port/platform/savestate.c host_vblank), never on the
 * game's fiber, and only reads the game's memory (game/st_automap.c): the game runs the same with or without it.
 *
 * With the automap on (port_automap.enabled), each vblank the game's side is read (game/st_automap.c): the player,
 * and the plan rebuilt when the area or its blocks' layout hash changes (a door's part swap). Off, nothing is read.
 *
 * The fog of war (automap_fog.c): revealed and walked at each poll in play, and kept in live.stamap, beside each
 * quick save, in each save state's "amap" section and in a sidecar per card save (named by the save data's hash,
 * seen in port/sdk/card.c). A new game starts empty; loading any of those brings its fog back.
 *
 * --automap-dump DIR: once ST.EXE is in play, every area's plan is built from the disc (FDAT.T members
 * area * 10 + 1, the map blocks, and area * 10 + 5, the collision model) and written as DIR/area_NN.png (the top
 * view: screen up is +z, right +x; floors shaded by height, lighter is higher) and DIR/area_NN.txt (its counts);
 * the area the player is in is also built from the game's memory, which must give the same plan, with the
 * player's cell in it. Then the run ends.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/automap.h>
#include <port/controls.h>
#include <port/host.h>
#include <port/names.h>
#include <port/overlays.h>

#include <port/savestate.h>

#include "../platform/data_dir.h"
#include "../render/render_png.h"
#include "automap_fog.h"
#include "automap_plan.h"

#define MEMBER_MAX (256 * 1024)
#define RECORDS_BYTES 0xF800 /* member area * 10 + 1: vis_records, vis_source_masks, vis_axis_masks */
#define EYE_HEIGHT 1600      /* the player's eye over the floor (the teleport's arrival points) */

static char dump_dir_buf[1024];
static const char *dump_dir;
static unsigned int dump_at; /* --automap-dump DIR@VBLANK: not before then */
static PortAutomapPlan live_plan = { .area = -1 };
static PortAutomapPlayer player = { .area = -1 };
static int full_open;
static int tried_area = -1;        /* the plan last built (or tried) */
static unsigned int tried_layout;

PortAutomapSettings port_automap = {
    .minimap = 1, .minimap_size = 24, .minimap_zoom = 3, .opacity = 85, .full_opacity = 92, .pause = 1,
    .fog_reach = 3,
};

/* the fog of war (automap_fog.c) and its files */
#define LIVE_DELAY 300     /* vblanks (5 s) after the last change before live.stamap is written */
#define REVEAL_EVERY 20    /* vblanks between reveals while the player stays in one cell (doors opening) */
#define SAVE_DATA_SIZE 7560 /* StSaveData: what a card save's sidecar is named by */
static AmapFog fog;
static int fog_apply = 1;          /* the plan's seen bits are to be made again from the fog */
static int live_started;           /* live.stamap read (once, when the automap first runs) */
static int live_dirty;             /* the fog changed since live.stamap was written */
static unsigned int live_changed;  /* the vblank of the last change */
static int last_program = -1;      /* the program the last poll saw */
static int new_game_pending;       /* ST.EXE started and no save was loaded yet: the fog is cleared in play */
static int state_loaded;           /* a save state was loaded: the program it brought back is not a start */
static long reveal_cell = -2;      /* the plan cell of the last reveal */
static unsigned int reveal_vblank;
static int disc_floor_cells[48]; /* the dump: each area's floor cells built from the disc (0: none) */

int port_automap_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];

    if (strcmp(arg, "--automap-cheats") == 0) {
        port_automap.reveal = port_automap.items = port_automap.creatures = port_automap.secrets =
            port_automap.hints = 1;
        return 1;
    }
    if (*i + 1 >= argc) {
        return 0;
    }
    if (strcmp(arg, "--automap-dump") == 0) {
        char *at;

        snprintf(dump_dir_buf, sizeof dump_dir_buf, "%s", argv[++*i]);
        at = strrchr(dump_dir_buf, '@');
        if (at != NULL) {
            *at = 0;
            dump_at = (unsigned int)strtoul(at + 1, NULL, 10);
        }
        dump_dir = dump_dir_buf;
        return 1;
    }
    return 0;
}

const char *port_automap_usage(void) {
    return "the automap (docs/AUTOMAP.md):\n"
           "  --automap         the automap on for this run (the settings file's automap = 1)\n"
           "  --automap-cheats  every cheat on (tests); the reveal cheat shows the whole map through the fog\n"
           "  --automap-fog-reach N  blocks (16 m) around you the fog of war clears, 1..6 (default 3)\n"
           "  --automap-dump DIR  once in play, every area's floor plan from the disc as DIR/area_NN.png and\n"
           "                    DIR/area_NN.txt, then exit\n";
}

const PortAutomapPlan *port_automap_plan(void) {
    return live_plan.layers != NULL && live_plan.area == player.area ? &live_plan : NULL;
}

/* ---- settings ---------------------------------------------------------------------------------------------- */

static const struct {
    const char *key;
    int *value;
    int min, max;
} keys[] = {
    { "automap", &port_automap.enabled, 0, 1 },
    { "automap_minimap", &port_automap.minimap, 0, 1 },
    { "automap_minimap_corner", &port_automap.minimap_corner, 0, 3 },
    { "automap_minimap_size", &port_automap.minimap_size, 10, 45 },
    { "automap_minimap_zoom", &port_automap.minimap_zoom, 1, 8 },
    { "automap_minimap_opacity", &port_automap.opacity, 20, 100 },
    { "automap_full_opacity", &port_automap.full_opacity, 40, 100 },
    { "automap_pause", &port_automap.pause, 0, 1 },
    { "automap_fog_reach", &port_automap.fog_reach, 1, 6 },
};

int port_automap_set_option(const char *key, const char *value) {
    size_t k;

    for (k = 0; k < sizeof keys / sizeof keys[0]; k++) {
        if (strcmp(key, keys[k].key) == 0) {
            char *end;
            long n = strtol(value, &end, 10);

            if (end == value || *end != 0 || n < keys[k].min || n > keys[k].max) {
                return -1;
            }
            if (keys[k].value == &port_automap.fog_reach && n != port_automap.fog_reach) {
                reveal_cell = -2; /* (reveal again at the new reach) */
            }
            *keys[k].value = (int)n;
            if (!port_automap.enabled) {
                full_open = 0;
            }
            return 0;
        }
    }
    return 1;
}

int port_automap_get_option(const char *key, char *out, int size) {
    size_t k;

    for (k = 0; k < sizeof keys / sizeof keys[0]; k++) {
        if (strcmp(key, keys[k].key) == 0) {
            snprintf(out, (size_t)size, "%d", *keys[k].value);
            return 0;
        }
    }
    return 1;
}

/* ---- the full map, the player --------------------------------------------------------------------------------- */

const char *automap_area_name(int area) {
    static char name[32];
    const char *s = st_names_area(area); /* the game's own (port/include/port/names.h, docs/NAMES.md) */

    if (s != NULL && s[0] != 0) {
        return s;
    }
    snprintf(name, sizeof name, "Area %d", area);
    return name;
}

static int area_has_map(int area) {
    /* the owner's call: the tower's stairwell (0, 40, 41) and the shops (44-47) get a title only */
    return area >= 0 && area != 0 && area != 40 && area != 41 && !(area >= 44 && area <= 47);
}

int port_automap_full_open(void) {
    return full_open;
}

void port_automap_set_full_open(int open) {
    if (open && (!port_automap.enabled || !player.in_play)) {
        return;
    }
    if (open != full_open) {
        full_open = open;
        port_log("[automap] full map %s (vblank %u)\n", open ? "open" : "closed", port_vblank_count);
    }
}

void port_automap_player(PortAutomapPlayer *out) {
    *out = player;
}

/* ---- the dump ------------------------------------------------------------------------------------------- */

/* a floor's grey-brown, lighter the higher (y min_y .. max_y) */
static void floor_rgb(const PortAutomapPlan *p, const PortAutomapLayer *l, unsigned char *px) {
    float t = p->max_y > p->min_y ? (float)(p->max_y - l->y) / (float)(p->max_y - p->min_y) : 1.0f;
    int k = (int)(40.0f + t * 150.0f);

    px[0] = (unsigned char)(k + 20 > 255 ? 255 : k + 20);
    px[1] = (unsigned char)(k + 10);
    px[2] = (unsigned char)k;
    switch (l->kind) {
    case PORT_AUTOMAP_WATER: px[0] = 50; px[1] = 90; px[2] = (unsigned char)(120 + k / 3); break;
    case PORT_AUTOMAP_FIRE: px[0] = (unsigned char)(170 + k / 4); px[1] = 70; px[2] = 20; break;
    case PORT_AUTOMAP_POISON: px[0] = 70; px[1] = (unsigned char)(110 + k / 3); px[2] = 50; break;
    case PORT_AUTOMAP_HURT: px[0] = (unsigned char)(130 + k / 4); px[1] = 60; px[2] = (unsigned char)(120 + k / 4); break;
    default: break;
    }
    if (l->flags & PORT_AUTOMAP_WALL) {
        px[0] = 215;
        px[1] = 200;
        px[2] = 160;
    }
}

static int write_picture(const PortAutomapPlan *p, const char *path, long mark) {
    int scale = p->width < 400 && p->height < 400 ? 2 : 1;
    int w = p->width * scale, h = p->height * scale, i, j, rc;
    unsigned char *rgba = malloc((size_t)w * h * 4);

    if (rgba == NULL) {
        return -1;
    }
    for (j = 0; j < h; j++) {
        for (i = 0; i < w; i++) {
            /* screen up is +z: the picture's top row is the plan's last */
            long cell = (long)(p->height - 1 - j / scale) * p->width + i / scale;
            const PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
            unsigned char *px = rgba + ((size_t)j * w + i) * 4;
            int n;

            px[0] = px[1] = px[2] = 12;
            px[3] = 255;
            for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
                if (!(l[n].flags & PORT_AUTOMAP_WALL) || n + 1 == PORT_AUTOMAP_LAYERS || l[n + 1].y == PORT_AUTOMAP_NO_Y) {
                    break; /* the highest open floor (a wall only where every floor is one) */
                }
            }
            if (n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y) {
                floor_rgb(p, &l[n], px);
            } else if (p->solid_top[cell * PORT_AUTOMAP_SOLIDS] != PORT_AUTOMAP_NO_Y) {
                px[0] = 120;
                px[1] = 110;
                px[2] = 90;
            }
            if (cell == mark) {
                px[0] = 255;
                px[1] = 40;
                px[2] = 40;
            }
        }
    }
    rc = render_write_png(path, rgba, w, h);
    free(rgba);
    return rc;
}

static int dump_area(int area, unsigned char *records, unsigned char *collision, const PortAutomapGame *g) {
    PortAutomapPlan plan = { .area = -1 };
    char path[1100];
    int size, floor_cells, layers, walls;
    long mark = -1;
    FILE *f;

    size = st_fdat_read_member(area * 10 + 1, records, MEMBER_MAX);
    if (size < RECORDS_BYTES) {
        port_log("[automap] area %d: cannot read its map blocks (%d)\n", area, size);
        return -1;
    }
    size = st_fdat_read_member(area * 10 + 5, collision, MEMBER_MAX);
    if (size <= 0 || amap_plan_build(&plan, area, records, collision, (unsigned int)size) != 0) {
        port_log("[automap] area %d: no plan\n", area);
        return -1;
    }
    if (g->ready && g->area == area) {
        mark = amap_plan_cell(&plan, (float)g->position[0], (float)g->position[2]);
    }
    amap_plan_counts(&plan, &floor_cells, &layers, &walls);
    if (area >= 0 && area < 48) {
        disc_floor_cells[area] = floor_cells;
    }
    snprintf(path, sizeof path, "%s/area_%02d.png", dump_dir, area);
    if (write_picture(&plan, path, mark) != 0) {
        port_log("[automap] cannot write %s\n", path);
    }
    snprintf(path, sizeof path, "%s/area_%02d.txt", dump_dir, area);
    if ((f = fopen(path, "w")) != NULL) {
        fprintf(f, "area %d\nblocks %d\ncells %d x %d (x0 %.0f z0 %.0f, %.0f units a cell)\nfloor_cells %d\n"
                   "layers %d\nwall_layers %d\ny %d .. %d\n",
            area, plan.blocks, plan.width, plan.height, (double)plan.x0, (double)plan.z0, (double)PORT_AUTOMAP_CELL,
            floor_cells, layers, walls, plan.min_y, plan.max_y);
        fclose(f);
    }
    port_log("[automap] area %02d (%d bytes): %d blocks, %d x %d cells, %d floor cells, %d layers (%d walls), y %d .. %d\n", area,
        size, plan.blocks, plan.width, plan.height, floor_cells, layers, walls, plan.min_y, plan.max_y);
    amap_plan_free(&plan);
    return 0;
}

/* the player's area from memory: its plan, the player's cell in it and the floor under the eye */
static int check_live(const PortAutomapGame *g) {
    long cell;
    int n, best = -1, floor_cells, layers, walls;

    if (amap_plan_build(&live_plan, g->area, g->records, g->collision, g->collision_size) != 0) {
        port_log("[automap] live area %d: no plan\n", g->area);
        return -1;
    }
    amap_plan_counts(&live_plan, &floor_cells, &layers, &walls);
    cell = amap_plan_cell(&live_plan, (float)g->position[0], (float)g->position[2]);
    if (cell >= 0) {
        const PortAutomapLayer *l = &live_plan.layers[cell * PORT_AUTOMAP_LAYERS];
        int foot = g->position[1] + EYE_HEIGHT;

        for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
            if (best < 0 || abs(l[n].y - foot) < abs(l[best].y - foot)) {
                best = n;
            }
        }
    }
    port_log("[automap] live area %02d: %d blocks, %d floor cells, %d layers; player at %d %d %d (block %d) %s%s",
        g->area, live_plan.blocks, floor_cells, layers, g->position[0], g->position[1], g->position[2], g->block,
        cell >= 0 ? "in the plan" : "OUTSIDE the plan", best >= 0 ? "" : ", no floor under him\n");
    if (best >= 0) {
        const PortAutomapLayer *l = &live_plan.layers[cell * PORT_AUTOMAP_LAYERS + best];

        port_log(", the floor at %d (eye %+d) of block %d\n", l->y, l->y - g->position[1], l->block);
    }
    /* the same plan as the disc's (but for the doors the game has opened: a few cells) */
    if (g->area >= 0 && g->area < 48 && abs(floor_cells - disc_floor_cells[g->area]) * 20 > disc_floor_cells[g->area]) {
        port_log("[automap] live area %02d: %d floor cells, the disc's plan %d\n", g->area, floor_cells,
            disc_floor_cells[g->area]);
        return -1;
    }
    return cell >= 0 && best >= 0 ? 0 : -1;
}

static void run_dump(const PortAutomapGame *g) {
    unsigned char *records = malloc(MEMBER_MAX), *collision = malloc(MEMBER_MAX);
    int i, done = 0, failed = 0;

    if (records == NULL || collision == NULL) {
        port_exit(1, "--automap-dump: out of memory");
    }
    for (i = 0; i < port_overlay_count; i++) {
        if (dump_area(port_overlays[i].area, records, collision, g) == 0) {
            done++;
        } else {
            failed++;
        }
    }
    free(records);
    free(collision);
    if (check_live(g) != 0) {
        failed++;
    }
    port_log("[automap] dump: %d areas written to %s, %d failed\n", done, dump_dir, failed);
    port_exit(failed ? 1 : 0, "--automap-dump done");
}

/* ---- the fog's files ------------------------------------------------------------------------------------------- */
/* (docs/AUTOMAP.md "Where the fog is kept") live.stamap and the card saves' sidecars are in the data folder's
 * automap/; a headless run (the tests) keeps them only when ST_DATA_DIR names a folder of its own, so that tests
 * never touch the player's. A quick save's sidecar is beside the quick save, wherever that is. */

static int files_allowed(void) {
    const char *dir = getenv("ST_DATA_DIR");

    return !port_options.headless || (dir != NULL && dir[0] != 0);
}

static void automap_path(char *out, size_t size, const char *sub, const char *name, int create) {
    char folder[1024];

    port_data_folder(folder, sizeof folder, "automap", create);
    if (sub != NULL) {
        char nested[64];

        snprintf(nested, sizeof nested, "automap/%s", sub);
        port_data_folder(folder, sizeof folder, nested, create);
    }
    snprintf(out, size, "%s/%s", folder, name);
}

/* <file without .stquick>.stamap */
static void quick_sidecar(char *out, size_t size, const char *quick_path) {
    size_t n = strlen(quick_path);

    if (n > 8 && strcmp(quick_path + n - 8, ".stquick") == 0) {
        snprintf(out, size, "%.*s.stamap", (int)(n - 8), quick_path);
    } else {
        snprintf(out, size, "%s.stamap", quick_path);
    }
}

static int fog_write(const char *path) {
    unsigned char *data;
    size_t size = amap_fog_serialize(&fog, &data);
    char tmp[1100];
    FILE *f;
    int ok;

    if (size == 0) {
        return -1;
    }
    snprintf(tmp, sizeof tmp, "%s.tmp", path); /* (written whole, then put in place) */
    f = fopen(tmp, "wb");
    ok = f != NULL && fwrite(data, 1, size, f) == size;
    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    free(data);
    if (ok) {
        remove(path);
        ok = rename(tmp, path) == 0;
    }
    if (!ok) {
        remove(tmp);
        port_log("[automap] cannot write %s\n", path);
        return -1;
    }
    return 0;
}

/* 0 and the fog replaced, or -1 (no such file, or not a fog file: the fog unchanged) */
static int fog_read(const char *path) {
    FILE *f = fopen(path, "rb");
    unsigned char *data;
    long size;
    int rc = -1;

    if (f == NULL) {
        return -1;
    }
    if (fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 &&
        (data = malloc((size_t)size)) != NULL) {
        if (fread(data, 1, (size_t)size, f) == (size_t)size) {
            rc = amap_fog_deserialize(&fog, data, (size_t)size);
        }
        free(data);
    }
    fclose(f);
    if (rc != 0) {
        port_log("[automap] %s is not a fog file of this version: left as it is\n", path);
    }
    return rc;
}

/* the cells seen in every area (the logs the tests read) */
static int fog_cells(void) {
    int a, n = 0;

    for (a = 0; a < AMAP_FOG_AREAS; a++) {
        n += amap_fog_count(&fog, a, 0);
    }
    return n;
}

static void fog_replaced(const char *why) {
    fog_apply = 1;
    live_dirty = 1;
    live_changed = port_vblank_count;
    reveal_cell = -2;
    port_log("[automap] fog: %s (%d cells seen, vblank %u)\n", why, fog_cells(), port_vblank_count);
}

/* live.stamap: written LIVE_DELAY after the last change (now: at once) */
static void live_flush(int now) {
    char path[1100];

    if (!live_dirty || !files_allowed() || (!now && port_vblank_count - live_changed < LIVE_DELAY)) {
        return;
    }
    live_dirty = 0;
    automap_path(path, sizeof path, NULL, "live.stamap", 1);
    fog_write(path);
}

static void live_at_exit(void) {
    live_flush(1);
}

static void live_start(void) {
    char path[1100];

    if (live_started) {
        return;
    }
    live_started = 1;
    atexit(live_at_exit);
    if (!files_allowed()) {
        return;
    }
    automap_path(path, sizeof path, NULL, "live.stamap", 0);
    if (fog_read(path) == 0) {
        fog_replaced("live.stamap read");
        live_dirty = 0;
    }
}

void port_automap_quick_saved(const char *quick_path) {
    char path[1100];

    quick_sidecar(path, sizeof path, quick_path);
    if (!port_automap.enabled) {
        remove(path); /* (the quick save before it in this slot had one: it is not this one's) */
        return;
    }
    if (fog_write(path) == 0) {
        port_log("[automap] fog written beside the quick save: %s (%d cells seen)\n", path, fog_cells());
    }
}

void port_automap_quick_loaded(const char *quick_path) {
    char path[1100];

    if (!port_automap.enabled) {
        return;
    }
    live_start();
    quick_sidecar(path, sizeof path, quick_path);
    if (fog_read(path) == 0) {
        new_game_pending = 0;
        fog_replaced("read beside the quick save");
    } else {
        port_log("[automap] no fog beside the quick save (%s): the fog stays as it is\n", path);
    }
}

/* The save state's "amap" section. Its globals are outside the state's images (st_sdk and the host): what is kept is
 * the fog as its file form, empty with the automap off. A state with none leaves the fog as it is. */
void port_automap_state(PortStateIo *io) {
    unsigned int size = 0;
    unsigned char *data = NULL;

    if (!io->loading && port_automap.enabled) {
        live_start();
        size = (unsigned int)amap_fog_serialize(&fog, &data);
        port_log("[automap] fog into the save state (%d cells seen)\n", fog_cells());
    }
    PORT_STATE(io, size);
    if (io->loading && size > 0) {
        data = malloc(size);
        if (data == NULL) {
            port_exit(1, "a save state's automap: out of memory");
        }
    }
    if (size > 0) {
        port_state_bytes(io, data, size);
    }
    if (io->loading) {
        state_loaded = 1;
        new_game_pending = 0;
        if (size > 0 && port_automap.enabled) {
            live_start();
            if (amap_fog_deserialize(&fog, data, size) == 0) {
                fog_replaced("from the save state");
            }
        }
        tried_area = -1; /* (the game's memory is another: the plan is built again) */
    }
    free(data);
}

/* the program changes and the card's saves (port/sdk/card.c) */
static void fog_session(const PortAutomapGame *g) {
    unsigned char data[SAVE_DATA_SIZE];
    int wrote;

    live_start();
    if (state_loaded) {
        state_loaded = 0;
        last_program = g->program;
    } else if (g->program != last_program) {
        last_program = g->program;
        if (g->program == 3) {
            new_game_pending = 1; /* (a card save loaded before play cancels it) */
        }
    }
    if (port_card_take_save_event(&wrote, data) && g->program == 3) {
        char name[64], path[1100];

        snprintf(name, sizeof name, "%016llx.stamap", amap_fog_hash(data, sizeof data));
        if (wrote) {
            if (files_allowed()) {
                automap_path(path, sizeof path, "card", name, 1);
                if (fog_write(path) == 0) {
                    port_log("[automap] card save: fog written to %s (%d cells seen)\n", path, fog_cells());
                }
            }
        } else {
            automap_path(path, sizeof path, "card", name, 0);
            if (files_allowed() && fog_read(path) == 0) {
                new_game_pending = 0;
                fog_replaced("a card save loaded: its fog");
            } else {
                new_game_pending = 0;
                port_log("[automap] card save loaded: no fog for it (%s), the fog stays as it is\n", name);
            }
        }
    }
}

/* ---- the poll ----------------------------------------------------------------------------------------------- */

void port_automap_vblank(void) {
    PortAutomapGame g;

    if (dump_dir != NULL && port_vblank_count >= dump_at) {
        st_automap_read(&g);
        if (g.ready && st_fdat_ready()) {
            run_dump(&g);
        }
        return;
    }
    if (!port_automap.enabled) {
        unsigned char data[SAVE_DATA_SIZE];
        int wrote;

        full_open = 0;
        player.in_play = 0;
        (void)port_card_take_save_event(&wrote, data); /* (a save made with the automap off has no fog) */
        return;
    }
    st_automap_read(&g);
    fog_session(&g);
    player.in_play = g.ready && !st_controls_menu_open();
    if (!g.ready) {
        live_flush(0);
        return; /* (the plan and the player stay as they were: a scene, a load, a menu) */
    }
    if (player.in_play && new_game_pending) {
        new_game_pending = 0;
        amap_fog_clear(&fog);
        fog_replaced("a new game: the fog starts empty");
    }
    if (g.area != player.area) {
        player.area = g.area;
        player.has_map = area_has_map(g.area);
        snprintf(player.title, sizeof player.title, "%s", automap_area_name(g.area));
    }
    player.x = (float)g.position[0];
    player.y = (float)(g.position[1] + EYE_HEIGHT);
    player.z = (float)g.position[2];
    player.heading = (float)g.heading * (6.2831853f / 4096.0f);
    if (player.has_map && (tried_area != g.area || tried_layout != amap_layout_hash(g.area, g.records))) {
        tried_area = g.area;
        tried_layout = amap_layout_hash(g.area, g.records);
        if (amap_plan_build(&live_plan, g.area, g.records, g.collision, g.collision_size) == 0) {
            port_log("[automap] area %d: plan %d x %d cells (%d blocks)\n", g.area, live_plan.width, live_plan.height,
                live_plan.blocks);
            fog_apply = 1;
        } else {
            port_log("[automap] area %d: no plan\n", g.area);
        }
    }
    if (live_plan.layers != NULL && live_plan.area == g.area) {
        if (fog_apply) {
            fog_apply = 0;
            amap_fog_apply(&fog, &live_plan, g.records);
            reveal_cell = -2;
        }
        if (player.in_play) {
            long cell = amap_plan_cell(&live_plan, player.x, player.z);
            int changed = amap_fog_walk(&fog, &live_plan, g.records, player.x, (int)player.y, player.z);

            if (cell != reveal_cell || port_vblank_count - reveal_vblank >= REVEAL_EVERY) {
                reveal_cell = cell;
                reveal_vblank = port_vblank_count;
                changed |= amap_fog_reveal(&fog, &live_plan, g.records, player.x, (int)player.y, player.z,
                    (float)port_automap.fog_reach * 4096.0f);
            }
            if (changed) {
                live_dirty = 1;
                live_changed = port_vblank_count;
            }
        }
    }
    live_flush(0);
    if (!player.in_play) {
        full_open = 0; /* (a menu or a scene came up under it) */
    }
}
