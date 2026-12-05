/*
 * The platform layer without SDL3 (-DST_SDL3=OFF): headless only. No window,
 * no GL, no pad but the comparison's replay; frames can still be dumped from
 * VRAM (--dump-frames, port/gpu).
 */
#include <port/host.h>
#include <port/platform.h>

#include "../gpu/gpu.h"

int platform_init(int flags) {
    if (!(flags & PLATFORM_HEADLESS)) {
        port_log("[platform] built without SDL3 (ST_SDL3=OFF): headless only, run with --headless\n");
        return -1;
    }
    return 0;
}

void platform_pump(void) {
}

void platform_present(void) {
}

void platform_shutdown(void) {
    if (port_options.verbose) {
        gpu_report();
    }
}

int platform_headless(void) {
    return 1;
}

unsigned int platform_pad_buttons(int port) {
    (void)port;
    return 0;
}

int platform_pad_connected(int port) {
    return port == 0;
}

void platform_vblank(void) {
}

void platform_apply_settings(void) {
}

/* the F1 menu (port/include/port/menu.h) needs a window: without SDL3 there is none */
#include <port/menu.h>

int menu_parse_option(int argc, char **argv, int *i) {
    (void)argc;
    (void)argv;
    (void)i;
    return 0;
}

const char *menu_usage(void) {
    return "";
}
