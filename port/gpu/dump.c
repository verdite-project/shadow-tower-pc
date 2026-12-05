/*
 * TEMPORARY (port/gpu/README.md): frame dumps. --dump-frames DIR writes the
 * display area as a PNG each time the game shows a new frame (PutDispEnv),
 * every --dump-every'th one; the comparison build can also write the whole VRAM
 * (gpu_dump_vram, tools/frame-compare).
 */
#include "gpu_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include "../render/render_png.h"
#include <port/render_record.h>

#ifdef _WIN32
#include <direct.h>
#define make_dir(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_dir(path) mkdir(path, 0777)
#endif

/* the PNG writer moved to port/render (render_png.c), which outlives the oracle */
int gpu_write_png(const char *path, const unsigned char *rgba, int w, int h) {
    return render_write_png(path, rgba, w, h);
}

static unsigned int frames_shown;

unsigned int gpu_frames_shown(void) {
    return frames_shown;
}

void gpu_frame_shown(void) {
    static unsigned char rgba[GPU_VRAM_W * GPU_VRAM_H * 4];
    unsigned int n = frames_shown++;
    int every = port_options.dump_every > 0 ? port_options.dump_every : 1;
    int w, h;
    char path[1024];

    /* --renderer native writes its own pictures (port/render/render.c) */
    if (port_options.dump_frames == NULL || n % (unsigned int)every != 0 || !render_oracle_draws()) {
        return;
    }
    if (n == 0) {
        make_dir(port_options.dump_frames); /* when missing; an error shows at the first write */
    }
    if (!gpu_display_rgba(rgba, &w, &h)) {
        return;
    }
    snprintf(path, sizeof path, "%s/frame_%06u.png", port_options.dump_frames, n);
    if (gpu_write_png(path, rgba, w, h) != 0) {
        port_log("[gpu] cannot write %s\n", path);
    }
}

/* the VRAM, and beside it (<path>.ops) the GP0 command that last wrote each pixel (A0h for
 * LoadImage, 80h MoveImage, 02h a fill), which compare_vram.py uses to sort differences by
 * primitive */
int gpu_dump_vram(const char *path) {
    char ops_path[1024];
    FILE *f = fopen(path, "wb");
    int ok = f != NULL && fwrite(gpu_vram, sizeof gpu_vram, 1, f) == 1;

    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    snprintf(ops_path, sizeof ops_path, "%s.ops", path);
    f = fopen(ops_path, "wb");
    if (f == NULL || fwrite(gpu_pixel_op, sizeof gpu_pixel_op, 1, f) != 1) {
        ok = 0;
    }
    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    return ok ? 0 : -1;
}
