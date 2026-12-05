/* port/render/render_png.c: PNG files of RGBA8 rows. Host code. */
#ifndef PORT_RENDER_PNG_H
#define PORT_RENDER_PNG_H

/* an RGB PNG (alpha dropped) of w x h RGBA8 rows, top row first; 0 written, -1 failed */
int render_write_png(const char *path, const unsigned char *rgba, int w, int h);

#endif
