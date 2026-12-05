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
    unsigned long prims_seen, prims_given; /* gpu_prims_given at the last picture, and since */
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
    } else if (strcmp(key, "filter") == 0 || strcmp(key, "filter_2d") == 0) {
        int f = strcmp(value, "bilinear") == 0 ? RF_BILINEAR : strcmp(value, "nearest") == 0 ? RF_NEAREST : -1;

        if (f < 0) {
            return -1;
        }
        if (key[6] == '_') {
            render_settings.filter_2d = f;
        } else {
            render_settings.filter_3d = f;
        }
    } else if (strcmp(key, "draw_distance") == 0) {
        double d = atof(value);

        if (!(d >= 1.0 && d <= 16.0)) {
            return -1;
        }
        render_settings.draw_distance = (float)d; /* (the depth cue only, until M2e) */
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
            strcmp(arg, "--render-debug") == 0) {
        const char *key = strcmp(arg, "--renderer") == 0 ? "renderer"
                          : strcmp(arg, "--render-scale") == 0 ? "scale"
                          : strcmp(arg, "--render-filter") == 0 ? "filter"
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
           "  --render-debug vram  native: show the VRAM store\n"
           "  --render-settings FILE  key = value lines: renderer, scale, ps1_look, filter, filter_2d, debug\n"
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

static void upload_vram(void) {
    VramRect rects[64];
    int n = vram_store_take_dirty(rects, 64);

    if (n > 0) {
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

/* the newest record into target `slot` at w x h */
static int draw_picture(int slot, int w, int h, int ps1_look, unsigned int draw_only, uint64_t now_ns, const RFrame *which) {
    static const float black[3] = { 0.0f, 0.0f, 0.0f };
    RenderSettings s = render_settings;
    RDrawCtx ctx;
    RUniforms u;
    const RFrame *cur = which != NULL ? which : render_latest(), *prev = which != NULL ? NULL : render_previous();

    s.ps1_look = ps1_look;
    s.draw_only = draw_only;
    upload_vram();
    if (backend->begin(slot, w, h, black) != 0) {
        return -1;
    }
    ctx.cur = cur;
    ctx.prev = prev;
    ctx.t = cur != NULL && prev != NULL ? render_tick_factor(prev->tick_ns, cur->tick_ns, now_ns, 250000000ull) : 1.0f;
    ctx.settings = &s;
    list.path_mask = draw_only;
    if (build_stats.on < 0) {
        const char *e = getenv("ST_RENDER_STATS");

        build_stats.on = e != NULL && *e != '\0' && *e != '0';
        if (build_stats.on) {
            atexit(stats_report);
        }
    }
    if (build_stats.on) {
        double t0 = stats_now_ms(), ms;

        render_build(&ctx, &list, &out);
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
        render_build(&ctx, &list, &out);
    }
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
    u.ps1_look = ps1_look;
    u.filter = ps1_look ? RF_NEAREST : s.filter_3d;
    u.near_z = 16.0f;
    u.far_z = 1048576.0f;
    if (cur != NULL && cur->fog.on) {
        u.fog = cur->fog;
        u.fog.far_z = u.fog.near_z + (u.fog.far_z - u.fog.near_z) * s.draw_distance;
    }
    render_draw_out(backend, &out, &u);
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
    int ow, oh, nw = 0, nh = 0;
    RCompareStats s;
    char path[1024];

    /* A picture the oracle was given no primitive for (the loading screen: images moved into the
     * display buffers, shown as is) is a frame op (M2e/M2f): nothing to compare. */
    if (!cmp.prims_given || !render_latest() || !gpu_display_rgba(pixels2, &ow, &oh)) {
        cmp.skipped++;
        return;
    }
    if (draw_picture(1, ow, oh, 1, render_settings.draw_only, 0, render_displayed()) != 0 || backend->read_rgba(1, pixels, PIXELS_MAX, &nw, &nh) != 0) {
        cmp.skipped++;
        return;
    }
    render_compare_rgba(pixels2, pixels, nw, nh, &s, heat);
    cmp.pictures++;
    if (s.off_share > cmp.worst) {
        cmp.worst = s.off_share;
        cmp.worst_frame = n;
    }
    if (cmp.log == NULL) {
        snprintf(path, sizeof path, "%s/compare.txt", render_settings.compare_dir);
        cmp.log = fopen(path, "w");
        if (cmp.log != NULL) {
            fprintf(cmp.log, "# frame w h same near off off_edge off_share (oracle vs native, 1x PS1 look)\n");
        }
    }
    if (cmp.log != NULL) {
        fprintf(cmp.log, "%u %d %d %ld %ld %ld %ld %.5f\n", n, nw, nh, s.same, s.one_step, s.off, s.off_edge, s.off_share);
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
    port_log("[render] compare: %u pictures, %u over the limit (%.3f), %u skipped; worst %.5f at frame %u\n",
        cmp.pictures, cmp.over, render_settings.compare_limit, cmp.skipped, cmp.worst, cmp.worst_frame);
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
    cmp.prims_given = gpu_prims_given - cmp.prims_seen;
    cmp.prims_seen = gpu_prims_given;
    if (render_settings.compare_dir != NULL && n % (unsigned int)render_settings.compare_every == 0) {
        compare_picture(n);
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
