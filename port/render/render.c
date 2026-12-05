/*
 * The native renderer (M2): settings, options, presentation, native frame dumps and the in-game
 * comparison with the oracle. Host code; docs/M2_CORE.md.
 *
 * --renderer oracle (default until the plan's M2i flips it) shows the M1 reference renderer;
 * --renderer native shows this one, and the oracle then never walks an ordering table (a path
 * that is not native yet is simply missing: the census names it). --render-compare DIR keeps the
 * oracle on screen and draws the native picture beside it at 1x in the PS1 look, compares the two
 * per picture and writes the numbers (and the pictures over the limit) into DIR.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <port/host.h>
#include <port/savestate.h>
#include "../gpu/gpu.h"
#include "render.h"
#include "render_png.h"
#include "../platform/osd.h"
#ifdef PORT_DRAW_CENSUS
#include <port/draw_census.h>
#endif

extern int port_program_current; /* game/st_overlay.c: the running program (3 = ST.EXE) */

#ifdef _WIN32
#include <direct.h>
#define make_dir(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_dir(path) mkdir(path, 0777)
#endif

RenderSettings render_settings = {
    RENDER_ORACLE, /* mode */
    0,             /* scale: the output's size */
    0,             /* ps1_look */
    RF_BILINEAR,   /* filter_3d */
    RF_NEAREST,    /* filter_2d */
    RF_BILINEAR,   /* filter_picture */
    RENDER_DEBUG_NONE,
    R_PATH_ALL,    /* draw_only */
    NULL, 1, 0.03, /* compare_dir, compare_every, compare_limit */
    NULL,          /* settings_path */
    1.0f,          /* draw_distance: retail */
};

static const RenderBackend *backend;
static RDrawList list;
static RDrawOut out;
static unsigned char *pixels, *pixels2, *heat; /* read-backs (at most 4096x2160) */
#define PIXELS_MAX (4096 * 2160 * 4)
static struct {
    unsigned int pictures, over, skipped, written;
    unsigned int fe_pictures, fe_over; /* front-end programs' pictures (M2f) */
    double worst;
    unsigned int worst_frame;
    FILE *log;
} cmp;

/* ---- options ------------------------------------------------------------------------------------ */

static const struct {
    const char *name;
    int path;
} path_names[] = {
    { "world", R_PATH_WORLD }, { "model", R_PATH_MODEL }, { "effect", R_PATH_EFFECT }, { "2d", R_PATH_2D },
    { "frontend", R_PATH_FRONTEND }, { "other", R_PATH_OTHER }, { "debug", R_PATH_DEBUG }, { "test", R_PATH_TEST },
};

/* "world,model" -> a mask; "all", "none" */
static int parse_paths(const char *s, unsigned int *mask) {
    unsigned int m = 0;

    while (*s) {
        size_t n = strcspn(s, ","), k;
        int found = 0;

        if (n == 3 && strncmp(s, "all", 3) == 0) {
            m = R_PATH_ALL;
            found = 1;
        } else if (n == 4 && strncmp(s, "none", 4) == 0) {
            found = 1;
        }
        for (k = 0; k < sizeof path_names / sizeof path_names[0] && !found; k++) {
            if (strlen(path_names[k].name) == n && strncmp(s, path_names[k].name, n) == 0) {
                m |= R_PATH_BIT(path_names[k].path);
                found = 1;
            }
        }
        if (!found) {
            return -1;
        }
        s += n;
        if (*s == ',') {
            s++;
        }
    }
    *mask = m;
    return 0;
}

static int set_option(const char *key, const char *value) {
    if (strcmp(key, "renderer") == 0) {
        if (strcmp(value, "oracle") == 0) {
            render_settings.mode = RENDER_ORACLE;
        } else if (strcmp(value, "native") == 0) {
            render_settings.mode = RENDER_NATIVE;
        } else {
            return -1;
        }
    } else if (strcmp(key, "scale") == 0) {
        render_settings.scale = atoi(value);
    } else if (strcmp(key, "ps1_look") == 0) {
        render_settings.ps1_look = atoi(value) != 0;
    } else if (strcmp(key, "filter") == 0 || strcmp(key, "filter_2d") == 0 || strcmp(key, "filter_picture") == 0) {
        int f = strcmp(value, "bilinear") == 0 ? RF_BILINEAR : strcmp(value, "nearest") == 0 ? RF_NEAREST : -1;

        if (f < 0) {
            return -1;
        }
        if (strcmp(key, "filter_2d") == 0) {
            render_settings.filter_2d = f;
        } else if (strcmp(key, "filter_picture") == 0) {
            render_settings.filter_picture = f;
        } else {
            render_settings.filter_3d = f;
        }
    } else if (strcmp(key, "draw_distance") == 0) {
        double d = atof(value);

        if (!(d >= 1.0 && d <= 16.0)) {
            return -1;
        }
        render_settings.draw_distance = (float)d; /* modern: the fog's far distance and the world's range */
    } else if (strcmp(key, "debug") == 0) {
        render_settings.debug = strcmp(value, "vram") == 0 ? RENDER_DEBUG_VRAM : RENDER_DEBUG_NONE;
    } else {
        return -1;
    }
    return 0;
}

int render_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];
    const char *next = *i + 1 < argc ? argv[*i + 1] : NULL;

    if (strcmp(arg, "--ps1-look") == 0) {
        render_settings.ps1_look = 1;
        return 1;
    }
    if (next == NULL) {
        return 0;
    }
    if (strcmp(arg, "--renderer") == 0 || strcmp(arg, "--render-scale") == 0 || strcmp(arg, "--render-filter") == 0 ||
            strcmp(arg, "--render-filter-2d") == 0 || strcmp(arg, "--render-filter-picture") == 0 ||
            strcmp(arg, "--render-debug") == 0 || strcmp(arg, "--draw-distance") == 0) {
        const char *key = strcmp(arg, "--renderer") == 0 ? "renderer"
                          : strcmp(arg, "--render-scale") == 0 ? "scale"
                          : strcmp(arg, "--render-filter") == 0 ? "filter"
                          : strcmp(arg, "--render-filter-2d") == 0 ? "filter_2d"
                          : strcmp(arg, "--render-filter-picture") == 0 ? "filter_picture"
                          : strcmp(arg, "--draw-distance") == 0 ? "draw_distance"
                                                                 : "debug";

        if (set_option(key, next) != 0) {
            fprintf(stderr, "[render] %s %s: not a choice\n", arg, next);
            exit(1);
        }
    } else if (strcmp(arg, "--render-compare") == 0) {
        render_settings.compare_dir = next;
    } else if (strcmp(arg, "--render-compare-every") == 0) {
        render_settings.compare_every = atoi(next);
    } else if (strcmp(arg, "--render-compare-limit") == 0) {
        render_settings.compare_limit = atof(next);
    } else if (strcmp(arg, "--draw-only") == 0) {
        if (parse_paths(next, &render_settings.draw_only) != 0) {
            fprintf(stderr, "[render] --draw-only %s: paths are world, model, effect, 2d, frontend, other, all, none\n",
                next);
            exit(1);
        }
    } else if (strcmp(arg, "--render-settings") == 0) {
        render_settings.settings_path = next;
    } else {
        return 0;
    }
    (*i)++;
    return 1;
}

const char *render_usage(void) {
    return "the renderer (docs/M2_CORE.md):\n"
           "  --renderer oracle|native  what is shown (default oracle: the M1 reference renderer)\n"
           "  --render-scale N  native internal resolution N x 240 (default 0: the window's size)\n"
           "  --ps1-look        native: the PS1's picture (1x, snapped, affine, OT order, 15-bit, dither)\n"
           "  --render-filter nearest|bilinear  native: 3D texture filtering (default bilinear)\n"
           "  --render-filter-2d nearest|bilinear  native: 2D (HUD, text, menus) filtering (default nearest)\n"
           "  --render-filter-picture nearest|bilinear  native: movies and pictures shown from VRAM (the title,\n"
           "                    the logos, the loading picture) scaled to the window (default bilinear)\n"
           "  --draw-distance N native, modern: extend the view N times (1..16; default 1: retail's fog and\n"
           "                    the map's range cut; creatures and objects keep retail's)\n"
           "  --render-debug vram  native: show the VRAM store\n"
           "  --render-settings FILE  key = value lines: renderer, scale, ps1_look, filter, filter_2d,\n"
           "                    filter_picture, debug, draw_distance\n"
           "  --render-compare DIR  show the oracle, draw native at 1x PS1 look beside it, compare\n"
           "                    each picture (DIR/compare.txt, PNGs of pictures over the limit)\n"
           "  --render-compare-every N, --render-compare-limit F  every Nth picture; the share of\n"
           "                    pixels allowed off by more than a 5-bit step (default 0.03)\n"
           "  --draw-only PATHS world,model,effect,2d,frontend,other,all,none: draw only these paths\n"
           "                    (the oracle too in --render-compare, in the comparison build)\n";
}

static void read_settings(const char *path) {
    FILE *f = fopen(path, "r");
    char line[256];

    if (f == NULL) {
        return; /* (no file: the defaults) */
    }
    while (fgets(line, sizeof line, f)) {
        char key[64], value[128];

        if (line[0] == '#' || sscanf(line, " %63[a-z_0-9] = %127s", key, value) != 2) {
            continue;
        }
        if (set_option(key, value) != 0) {
            port_log("[render] %s: ignoring %s = %s\n", path, key, value);
        }
    }
    fclose(f);
}

static void compare_report(void);

int render_options_done(void) {
    if (render_settings.settings_path != NULL) {
        read_settings(render_settings.settings_path);
    }
    if (render_settings.compare_every < 1) {
        render_settings.compare_every = 1;
    }
    if (render_settings.compare_dir != NULL) {
        render_settings.mode = RENDER_ORACLE; /* the oracle is shown; native is drawn beside it */
        make_dir(render_settings.compare_dir);
        atexit(compare_report);
        if (render_settings.draw_only != R_PATH_ALL) {
#ifdef PORT_DRAW_CENSUS
            port_census_track();
#else
            port_log("[render] --draw-only: the oracle's side needs the comparison build (ST_STATE_COMPARE); "
                     "it draws every path\n");
#endif
        }
    }
    render_records_init();
    return 0;
}

int render_oracle_draws(void) {
    return render_settings.mode == RENDER_ORACLE;
}

#ifdef PORT_DRAW_CENSUS
static int oracle_filter(const void *prim, int from_drawprim) {
    return (render_settings.draw_only & R_PATH_BIT(port_census_prim_path(prim, from_drawprim))) != 0;
}
#endif

/* ---- drawing ----------------------------------------------------------------------------------- */

int render_init(int es) {
#ifdef ST_HAVE_GL
    backend = &render_backend_gl;
#else
    (void)es;
    return -1;
#endif
    if (backend->init(es) != 0) {
        port_log("[render] the native renderer's GL backend did not start\n");
        backend = NULL;
        return -1;
    }
    pixels = malloc(PIXELS_MAX);
    pixels2 = malloc(PIXELS_MAX);
    heat = malloc(PIXELS_MAX);
    vram_store_touch_all();
#ifdef PORT_DRAW_CENSUS
    if (render_settings.compare_dir != NULL && render_settings.draw_only != R_PATH_ALL) {
        gpu_prim_filter = oracle_filter;
    }
#endif
    return 0;
}

void render_shutdown(void) {
    if (backend != NULL) {
        backend->shutdown();
    }
    backend = NULL;
}

int render_ready(void) {
    return backend != NULL;
}

/* the VRAM on the GPU: the live store (its changes uploaded by dirty tiles), or a closed record's copy
 * (RFrame.vram: the textures as they were when it was drawn), uploaded whole once */
static r_u32 gpu_vram_serial; /* 0: the live store */

static void use_vram(const RFrame *f) {
    VramRect rects[64];
    int n;

    if (f != NULL && f->vram_valid) {
        if (gpu_vram_serial != f->vram_serial) {
            VramRect all = { 0, 0, VRAM_STORE_W, VRAM_STORE_H };

            backend->upload_vram(f->vram, &all, 1);
            gpu_vram_serial = f->vram_serial;
        }
        return;
    }
    n = vram_store_take_dirty(rects, 64);
    if (gpu_vram_serial != 0) {
        VramRect all = { 0, 0, VRAM_STORE_W, VRAM_STORE_H };

        backend->upload_vram(vram_store, &all, 1);
        gpu_vram_serial = 0;
    } else if (n > 0) {
        backend->upload_vram(vram_store, rects, n);
    }
}

/* ST_RENDER_STATS=1 (environment): the CPU time render_build takes per picture (every emitter, the
 * ordering, the vertices), reported at exit with the primitive count and the record's size.A measurement aid (docs/M2_CORE.md
 * "Performance"); it changes nothing else. */
static struct {
    int on;
    long pictures;
    double total_ms, max_ms;
    double prims;
    double rec_bytes, rec_max;
} build_stats = { -1, 0, 0.0, 0.0, 0.0, 0.0, 0.0 };

static void stats_report(void);

static double stats_now_ms(void) {
    struct timespec ts;

#ifdef _WIN32
    timespec_get(&ts, TIME_UTC);
#else
    clock_gettime(CLOCK_MONOTONIC, &ts); /* POSIX: timespec_get is C11 and the port builds as C99 */
#endif
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1.0e6;
}

/* per picture target (0 the picture, 1 the comparison's): the record it holds (a record drawn over
 * the last picture, R_BASE_KEEP, is drawn once) and its saved screen (two targets each, 2 + 2 * slot
 * + snap, so that a saved screen of a menu over the saved screen can be drawn from the last one) */
static struct {
    int valid;
    r_u32 shows;
    int w, h;
    r_u32 snap_id;
    int snap;
} slots[2];

static void build_timed(const RDrawCtx *ctx, const RFrame *cur) {
    if (build_stats.on < 0) {
        const char *e = getenv("ST_RENDER_STATS");

        build_stats.on = e != NULL && *e != '\0' && *e != '0';
        if (build_stats.on) {
            atexit(stats_report);
        }
    }
    if (build_stats.on) {
        double t0 = stats_now_ms(), ms;

        render_build(ctx, &list, &out);
        ms = stats_now_ms() - t0;
        build_stats.pictures++;
        build_stats.total_ms += ms;
        build_stats.max_ms = ms > build_stats.max_ms ? ms : build_stats.max_ms;
        build_stats.prims += list.count;
        if (cur != NULL) {
            build_stats.rec_bytes += cur->used;
            build_stats.rec_max = cur->used > build_stats.rec_max ? cur->used : build_stats.rec_max;
        }
    } else {
        render_build(ctx, &list, &out);
    }
}

/* the record's primitives into the bound target */
static void draw_prims(const RenderSettings *s, const RFrame *cur, const RFrame *prev, uint64_t now_ns) {
    RDrawCtx ctx;
    RUniforms u;

    ctx.cur = cur;
    ctx.prev = prev;
    ctx.t = cur != NULL && prev != NULL ? render_tick_factor(prev->tick_ns, cur->tick_ns, now_ns, 250000000ull) : 1.0f;
    ctx.settings = s;
    list.path_mask = s->draw_only;
    build_timed(&ctx, cur);
    memset(&u, 0, sizeof u);
    u.screen_w = cur != NULL ? (float)cur->screen_w : 320.0f;
    u.screen_h = cur != NULL ? (float)cur->screen_h : 240.0f;
    if (cur != NULL) {
        u.proj = cur->proj;
    } else {
        u.proj.h = 300.0f;
        u.proj.ofs_x = 160.0f;
        u.proj.ofs_y = 120.0f;
    }
    u.ps1_look = s->ps1_look;
    u.filter = s->ps1_look ? RF_NEAREST : s->filter_3d;
    u.near_z = 16.0f;
    u.far_z = 1048576.0f;
    if (cur != NULL && cur->fog.on) {
        u.fog = cur->fog;
        if (!s->ps1_look) {
            u.fog.far_z = u.fog.near_z + (u.fog.far_z - u.fog.near_z) * s->draw_distance;
        }
    }
    render_draw_out(backend, &out, &u);
}

/* record `cur` into `target` at w x h, from its frame operation's base: cleared, over the last
 * picture (target `keep_from`'s, or the target's own when it is `target`), the VRAM rectangle, or the
 * saved screen (target `snap_from`) */
static int draw_record(int target, int w, int h, const RenderSettings *s, const RFrame *cur, const RFrame *prev,
    uint64_t now_ns, int keep_from, int snap_from) {
    float rgb[3] = { 0.0f, 0.0f, 0.0f };
    int base = cur != NULL ? cur->base : R_BASE_CLEAR;

    use_vram(cur);
    if (base == R_BASE_CLEAR && cur != NULL) {
        rgb[0] = (float)cur->base_rgb[0] / 255.0f;
        rgb[1] = (float)cur->base_rgb[1] / 255.0f;
        rgb[2] = (float)cur->base_rgb[2] / 255.0f;
    }
    if (backend->begin(target, w, h, base == R_BASE_KEEP && keep_from == target ? NULL : rgb) != 0) {
        return -1;
    }
    if (base == R_BASE_KEEP && keep_from != target && keep_from >= 0) {
        backend->blit(keep_from);
    } else if (base == R_BASE_VRAM) {
        backend->vram_rect(cur->base_rect[0], cur->base_rect[1], cur->base_rect[2], cur->base_rect[3],
            (cur->base_24 ? R_VRAM_RECT_24 : 0) |
                (!s->ps1_look && s->filter_picture == RF_BILINEAR ? R_VRAM_RECT_BILINEAR : 0));
    } else if (base == R_BASE_SNAPSHOT && snap_from >= 0) {
        backend->blit(snap_from);
    } else if (base == R_BASE_SNAPSHOT) {
        /* M2f: no saved screen of ours (a state was loaded in a menu: the records are not in it): the saved
         * screen as the game loaded it into the frame buffer, from the state's RAM (the PS1's 320x240) */
        backend->vram_rect(cur->base_rect[0], cur->base_rect[1], cur->base_rect[2], cur->base_rect[3],
            !s->ps1_look && s->filter_picture == RF_BILINEAR ? R_VRAM_RECT_BILINEAR : 0);
    }
    if (cur == NULL || !cur->clip_empty) {
        draw_prims(s, cur, prev, now_ns);
    }
    return 0;
}

/* the saved screen as slot `slot` draws it (built once per saved screen, at the slot's size): the
 * target that holds it, or -1 */
static int saved_screen(int slot, int w, int h, const RenderSettings *s) {
    r_u32 id;
    const RFrame *f = render_saved(&id);
    int old = 2 + slot * 2 + slots[slot].snap, next = 2 + slot * 2 + (1 - slots[slot].snap);

    if (f == NULL) {
        return -1;
    }
    if (slots[slot].snap_id == id) {
        return old;
    }
    /* the newest picture when the game saved it, drawn as it was then (its VRAM copy) */
    if (draw_record(next, w, h, s, f, NULL, 0, slot, slots[slot].snap_id != 0 ? old : -1) != 0) {
        return -1;
    }
    slots[slot].snap = 1 - slots[slot].snap;
    slots[slot].snap_id = id;
    return next;
}

/* a record (the newest, or `which`) into target `slot` (0 the picture, 1 the comparison's) at w x h */
static int draw_picture(int slot, int w, int h, int ps1_look, unsigned int draw_only, uint64_t now_ns, const RFrame *which) {
    RenderSettings s = render_settings;
    const RFrame *cur = which != NULL ? which : render_latest(), *prev = which != NULL ? NULL : render_previous();
    int snap = -1;

    s.ps1_look = ps1_look;
    s.draw_only = draw_only;
    if (cur != NULL && cur->base == R_BASE_KEEP && slots[slot].valid && slots[slot].shows == cur->index &&
            slots[slot].w == w && slots[slot].h == h) {
        return 0; /* drawn over the last picture once: the target holds it */
    }
    if (cur != NULL && cur->base == R_BASE_SNAPSHOT) {
        snap = saved_screen(slot, w, h, &s);
    }
    if (draw_record(slot, w, h, &s, cur, prev, now_ns, slot, snap) != 0) {
        return -1;
    }
    slots[slot].valid = cur != NULL;
    slots[slot].shows = cur != NULL ? cur->index : 0;
    slots[slot].w = w;
    slots[slot].h = h;
    if (slot == 0 && s.debug == RENDER_DEBUG_VRAM) {
        backend->vram_view();
    }
    return 0;
}

/* the OSD's line as an RGBA overlay at 320x240 (port/platform/osd.c draws into RGB rows) */
static const unsigned char *osd_overlay(int *w, int *h) {
    static unsigned char rgba[320 * 240 * 4];
    int i;

    if (port_state_osd_text() == NULL) {
        return NULL;
    }
    memset(rgba, 1, sizeof rgba); /* a colour the OSD never draws */
    port_osd_draw(rgba, 320, 240);
    for (i = 0; i < 320 * 240; i++) {
        unsigned char *p = &rgba[i * 4];

        p[3] = p[0] == 1 && p[1] == 1 && p[2] == 1 ? 0 : 255;
    }
    *w = 320;
    *h = 240;
    return rgba;
}

void render_present(unsigned int fbo, int target_w, int target_h, uint64_t now_ns) {
    int vw, vh, w, h, ow = 0, oh = 0;
    const unsigned char *osd;
    const RFrame *cur = render_latest();

    if (backend == NULL || target_w <= 0 || target_h <= 0) {
        return;
    }
    /* the picture is 4:3 (widescreen is M2g's) */
    if (target_w * 3 > target_h * 4) {
        vh = target_h;
        vw = target_h * 4 / 3;
    } else {
        vw = target_w;
        vh = target_w * 3 / 4;
    }
    if (render_settings.ps1_look) {
        w = cur != NULL ? cur->screen_w : 320;
        h = cur != NULL ? cur->screen_h : 240;
    } else if (render_settings.scale > 0) {
        w = render_settings.scale * 320;
        h = render_settings.scale * 240;
    } else {
        w = vw;
        h = vh;
    }
    if (draw_picture(0, w, h, render_settings.ps1_look, render_settings.draw_only, now_ns, NULL) != 0) {
        return;
    }
    osd = osd_overlay(&ow, &oh);
    backend->present(fbo, target_w, target_h, (target_w - vw) / 2, (target_h - vh) / 2, vw, vh,
        render_settings.ps1_look, osd, ow, oh);
}

/* ---- native frame dumps and the comparison ------------------------------------------------------ */

static void compare_picture(unsigned int n) {
    int ow, oh, nw = 0, nh = 0, fe;
    RCompareStats s;
    char path[1024];

    /* (M2e: the pictures the oracle was given no primitive for, the loading screen's, are frame
     * operations native draws too: compared like the rest) */
    if (!render_latest() || !gpu_display_rgba(pixels2, &ow, &oh)) {
        cmp.skipped++;
        return;
    }
    if (draw_picture(1, ow, oh, 1, render_settings.draw_only, 0, render_displayed()) != 0 || backend->read_rgba(1, pixels, PIXELS_MAX, &nw, &nh) != 0) {
        cmp.skipped++;
        return;
    }
    render_compare_rgba(pixels2, pixels, nw, nh, &s, heat);
    /* (M2f: the front-end programs' pictures are native too: counted with the rest, and also apart) */
    fe = port_program_current != 3;
    if (fe) {
        cmp.fe_pictures++;
        cmp.fe_over += s.off_share > render_settings.compare_limit;
    }
    cmp.pictures++;
    if (s.off_share > cmp.worst) {
        cmp.worst = s.off_share;
        cmp.worst_frame = n;
    }
    if (cmp.log == NULL) {
        snprintf(path, sizeof path, "%s/compare.txt", render_settings.compare_dir);
        cmp.log = fopen(path, "w");
        if (cmp.log != NULL) {
            fprintf(cmp.log, "# frame w h same near off off_edge off_share frontend (oracle vs native, 1x PS1 look; "
                             "frontend 1: a front-end program's picture)\n");
        }
    }
    if (cmp.log != NULL) {
        fprintf(cmp.log, "%u %d %d %ld %ld %ld %ld %.5f %d\n", n, nw, nh, s.same, s.one_step, s.off, s.off_edge, s.off_share,
            fe);
    }
    if (s.off_share > render_settings.compare_limit) {
        cmp.over++;
        if (cmp.written < 50) {
            cmp.written++;
            snprintf(path, sizeof path, "%s/frame_%06u_oracle.png", render_settings.compare_dir, n);
            render_write_png(path, pixels2, nw, nh);
            snprintf(path, sizeof path, "%s/frame_%06u_native.png", render_settings.compare_dir, n);
            render_write_png(path, pixels, nw, nh);
            snprintf(path, sizeof path, "%s/frame_%06u_heat.png", render_settings.compare_dir, n);
            render_write_png(path, heat, nw, nh);
        }
    }
}

static void compare_report(void) {
    if (render_settings.compare_dir == NULL) {
        return;
    }
    if (cmp.log != NULL) {
        fclose(cmp.log);
        cmp.log = NULL;
    }
    port_log("[render] compare: %u pictures, %u over the limit (%.3f), %u skipped; worst %.5f at frame %u; "
             "front end: %u pictures, %u over\n",
        cmp.pictures, cmp.over, render_settings.compare_limit, cmp.skipped, cmp.worst, cmp.worst_frame, cmp.fe_pictures,
        cmp.fe_over);
}

static void stats_report(void) {
    if (build_stats.on > 0 && build_stats.pictures > 0) {
        port_log("[render] build: %ld pictures, %.4f ms mean, %.3f ms max, %.0f primitives mean; record %.1f KiB mean, %.1f KiB max\n",
            build_stats.pictures, build_stats.total_ms / (double)build_stats.pictures, build_stats.max_ms,
            build_stats.prims / (double)build_stats.pictures, build_stats.rec_bytes / (double)build_stats.pictures / 1024.0,
            build_stats.rec_max / 1024.0);
        build_stats.pictures = 0;
    }
}

void render_report(void) {
    compare_report();
    stats_report();
}

void render_frame_shown(unsigned int n) {
    char path[1024];
    int w, h;

    if (backend == NULL) {
        return;
    }
    if (render_settings.compare_dir != NULL && n % (unsigned int)render_settings.compare_every == 0) {
        compare_picture(n);
    } else if (render_settings.compare_dir != NULL) {
        /* the pictures between the compared ones are drawn too (not read back): a picture drawn over
         * the last one (R_BASE_KEEP: the loading screen, the menus) needs the one before it */
        int ow, oh;

        if (render_latest() && gpu_display_rgba(pixels2, &ow, &oh)) {
            draw_picture(1, ow, oh, 1, render_settings.draw_only, 0, render_displayed());
        }
    }
    if (render_settings.mode == RENDER_NATIVE && port_options.dump_frames != NULL) {
        int every = port_options.dump_every > 0 ? port_options.dump_every : 1;

        if (n % (unsigned int)every != 0) {
            return;
        }
        {
            static int made;

            if (!made) {
                made = 1;
                make_dir(port_options.dump_frames); /* when missing; an error shows at the first write */
            }
        }
        /* the native picture at its internal resolution (target 0, as last presented) */
        if (backend->read_rgba(0, pixels, PIXELS_MAX, &w, &h) == 0) {
            snprintf(path, sizeof path, "%s/frame_%06u.png", port_options.dump_frames, n);
            if (render_write_png(path, pixels, w, h) != 0) {
                port_log("[render] cannot write %s\n", path);
            }
        }
    }
}
