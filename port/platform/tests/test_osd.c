/*
 * The on-screen line (port/platform/osd.c): a message is drawn white with a black shadow at the
 * picture's top left, nothing else is touched, and no message draws nothing. With an argument it
 * also writes the picture as a PGM file to look at.
 */
#include <stdio.h>
#include <string.h>

#include "../osd.h"

static const char *text;

const char *port_state_osd_text(void) {
    return text;
}

int main(int argc, char **argv) {
    enum { W = 320, H = 240 };
    static unsigned char rgba[W * H * 4];
    int white = 0, black = 0, other = 0, below = 0, i;

    memset(rgba, 128, sizeof(rgba));
    text = NULL;
    port_osd_draw(rgba, W, H);
    for (i = 0; i < W * H * 4; i++) {
        if (rgba[i] != 128) {
            printf("FAIL: no message, but pixel %d changed\n", i / 4);
            return 1;
        }
    }
    text = "State saved: slot 1";
    port_osd_draw(rgba, W, H);
    for (i = 0; i < W * H; i++) {
        const unsigned char *p = rgba + i * 4;

        if (p[0] == 255 && p[1] == 255 && p[2] == 255) {
            white++;
        } else if (p[0] == 0 && p[1] == 0 && p[2] == 0) {
            black++;
        } else if (p[0] != 128 || p[1] != 128 || p[2] != 128 || p[3] != 128) {
            other++;
        }
        if (p[0] != 128 && i / W > 6 + 9) {
            below++;
        }
    }
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");

        if (f != NULL) {
            fprintf(f, "P5\n%d %d\n255\n", W, H);
            for (i = 0; i < W * H; i++) {
                fputc(rgba[i * 4], f);
            }
            fclose(f);
        }
    }
    /* "STATE SAVED: SLOT 1": 16 drawn glyphs of 5x7, some 10 to 20 pixels each */
    if (white < 150 || black < 100 || other != 0 || below != 0) {
        printf("FAIL: %d white, %d black, %d other, %d below the line\n", white, black, other, below);
        return 1;
    }
    printf("ok: %d white, %d shadow pixels\n", white, black);
    return 0;
}
