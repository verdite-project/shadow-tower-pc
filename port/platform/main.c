/*
 * The program's entry: the options, the host buffers, the disc, then the
 * program state machine that stands in for PSX.EXE (game/st_programs.c).
 * M0 is headless and silent: no window, no audio.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/disc.h>
#include <port/host.h>
#include <port/images.h>
#include <port/memory.h>
#include <port/programs.h>

static void usage(void) {
    fprintf(stderr,
        "usage: shadowtower --disc <Shadow Tower (USA).cue|.bin|.iso> [options]\n"
        "  --frames N        stop after N main-loop frames (default 0: run on)\n"
        "  --max-vblanks N   stop with exit code 2 if N vblanks pass first (default 0: never)\n"
        "  -v, --verbose     log each SDK stub's first call and the images\n"
        "The disc may also be given as the ST_DISC environment variable.\n");
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];

        if (strcmp(arg, "--disc") == 0 && i + 1 < argc) {
            port_options.disc = argv[++i];
        } else if (strcmp(arg, "--frames") == 0 && i + 1 < argc) {
            port_options.frames = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(arg, "--max-vblanks") == 0 && i + 1 < argc) {
            port_options.max_vblanks = (int)strtol(argv[++i], NULL, 10);
        } else if (strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0) {
            port_options.verbose++;
        } else {
            usage();
            return strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0 ? 0 : 1;
        }
    }
    if (port_options.disc == NULL) {
        port_options.disc = getenv("ST_DISC");
    }
    if (port_options.disc == NULL) {
        usage();
        return 1;
    }

    port_install_crash_handler();
    port_memory_init();
    port_images_init();
    if (port_disc_open(port_options.disc) != 0) {
        return 1;
    }
    port_programs_run();
}
