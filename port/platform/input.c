/*
 * Input replay (--input): pad 1's buttons from a PCSX-Redux drive script
 * (tools/state-compare/README.md). The script's lines are
 *
 *     <frame> press <BUTTON> <frames>
 *
 * where <frame> counts PCSX-Redux vertical blanks from the emulator's start
 * and the button is held for <frames> of them (other commands are ignored).
 * The port skips TITLE.EXE and OPTXT.EXE and loads faster, so its vblanks are
 * not the script's: --input-sync F names the script frame at which the retail
 * run reached its first main-loop frame (the drive script logs it), and the
 * port maps that frame to its own first main-loop frame:
 *
 *     script frame = F + (port vblank - port vblank at the first main-loop frame) + delay
 *
 * --input-delay shifts the mapping by whole vblanks (default 0). Presses
 * before the sync point (the title screens) are dropped.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/replay.h>

typedef struct {
    long start; /* script frame of the press */
    long end; /* first frame it is released */
    unsigned int mask;
} Press;

static Press *presses;
static int press_count;
static int synced;
static unsigned int sync_vblank;

static const char *const button_names[16] = {
    "SELECT", "L3", "R3", "START", "UP", "RIGHT", "DOWN", "LEFT",
    "L2", "R2", "L1", "R1", "TRIANGLE", "CIRCLE", "CROSS", "SQUARE",
};

int port_input_load(const char *path) {
    FILE *f = fopen(path, "r");
    char line[512];

    if (f == NULL) {
        port_log("[input] cannot open %s\n", path);
        return -1;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        long frame, frames = 3;
        char cmd[32], button[32];
        int fields = sscanf(line, " %ld %31s %31s %ld", &frame, cmd, button, &frames);
        int bit;

        if (fields < 3 || strcmp(cmd, "press") != 0) {
            continue;
        }
        for (bit = 0; bit < 16 && strcmp(button_names[bit], button) != 0; bit++) {
        }
        if (bit == 16) {
            port_log("[input] %s: unknown button %s\n", path, button);
            fclose(f);
            return -1;
        }
        presses = realloc(presses, sizeof *presses * (size_t)(press_count + 1));
        presses[press_count].start = frame;
        presses[press_count].end = frame + frames;
        presses[press_count].mask = 1u << bit;
        press_count++;
    }
    fclose(f);
    port_log("[input] %d presses from %s, sync at script frame %d (delay %d)\n", press_count, path,
        port_options.input_sync, port_options.input_delay);
    return 0;
}

void port_input_sync(unsigned int vblank) {
    if (!synced) {
        synced = 1;
        sync_vblank = vblank;
    }
}

unsigned int port_input_buttons(unsigned int vblank) {
    unsigned int mask = 0;
    long frame;
    int i;

    if (!synced || press_count == 0) {
        return 0;
    }
    frame = (long)port_options.input_sync + (long)(vblank - sync_vblank) + port_options.input_delay;
    for (i = 0; i < press_count; i++) {
        /* drive.lua: pressed at the vblank that reaches `start`, released at the one that reaches `end` */
        if (frame >= presses[i].start && frame < presses[i].end && presses[i].start >= port_options.input_sync) {
            mask |= presses[i].mask;
        }
    }
    return mask;
}
