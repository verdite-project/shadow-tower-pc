/*
 * The state capture's output (--state-out, --state-full): one line per
 * main-loop frame with the hash of each watched entity, and inside the
 * --state-full range one line with every watched value. PCSX-Redux writes the
 * same lines (tools/state-compare/state.lua); tools/state-compare/compare.py
 * compares them.
 *
 *   # groups name:count ...      once
 *   F <frame> <vblanks since frame 0> <hash>...
 *   V <frame> <value>...         (hex)
 */
#include <stdio.h>

#include <port/host.h>
#include <port/replay.h>

#include "../gpu/gpu.h"

static FILE *out;
static FILE *full;
static int vram_pending = -1;

static void vram_dump(unsigned int frame) {
    char path[1024];

    snprintf(path, sizeof path, "%s/vram_%06u.bin", port_options.vram_out, frame);
    if (gpu_dump_vram(path) != 0) {
        port_log("[state] cannot write %s\n", path);
    }
}

int port_state_enabled(void) {
    return port_options.state_out != NULL;
}

void port_state_header(int groups, const char *const *names, const int *counts, unsigned int values) {
    char path[1024];
    int i;

    out = fopen(port_options.state_out, "w");
    if (out == NULL) {
        port_log("[state] cannot write %s\n", port_options.state_out);
        port_exit(1, "state output");
    }
    snprintf(path, sizeof path, "%s.full", port_options.state_out);
    if (port_options.state_full_to >= port_options.state_full_from && port_options.state_full_to > 0) {
        full = fopen(path, "w");
    }
    fprintf(out, "# shadowtower state capture: %u values per frame\n# groups", values);
    for (i = 0; i < groups; i++) {
        fprintf(out, " %s:%d", names[i], counts[i]);
    }
    fprintf(out, "\n");
}

void port_state_write(unsigned int frame, unsigned int vblank_rel, const unsigned int *hashes, int nh,
    const unsigned int *values, int nv) {
    int i;

    fprintf(out, "F %u %u", frame, vblank_rel);
    for (i = 0; i < nh; i++) {
        fprintf(out, " %08x", hashes[i]);
    }
    fprintf(out, "\n");
    if (full != NULL && (int)frame >= port_options.state_full_from && (int)frame <= port_options.state_full_to) {
        fprintf(full, "V %u", frame);
        for (i = 0; i < nv; i++) {
            fprintf(full, " %08x", values[i]);
        }
        fprintf(full, "\n");
        fflush(full);
    }
    if ((frame & 63) == 0) {
        fflush(out);
    }
    /* tools/frame-compare: the whole VRAM, every --vram-every'th frame (PCSX-Redux's state.lua
     * writes the same frames with ST_VRAM_EVERY), now or at the next vblank */
    if (port_options.vram_out != NULL) {
        unsigned int every = port_options.vram_every > 0 ? (unsigned int)port_options.vram_every : 10;

        if (frame % every == 0) {
            if (port_options.vram_at_vblank) {
                vram_pending = (int)frame;
            } else {
                vram_dump(frame);
            }
        }
    }
}

/* the vblank's start (port/sdk/etc.c): a --vram-at-vblank dump that waits for it */
void port_state_vblank(void) {
    if (vram_pending >= 0) {
        vram_dump((unsigned int)vram_pending);
        vram_pending = -1;
    }
}

void port_state_close(void) {
    if (out != NULL) {
        fclose(out);
        out = NULL;
    }
    if (full != NULL) {
        fclose(full);
        full = NULL;
    }
}
