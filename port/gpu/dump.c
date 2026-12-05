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

#ifdef _WIN32
#include <direct.h>
#define make_dir(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_dir(path) mkdir(path, 0777)
#endif

static uint32_t crc_table[256];

static uint32_t crc32_update(uint32_t crc, const unsigned char *p, size_t n) {
    size_t i;

    if (crc_table[1] == 0) {
        for (uint32_t c, k = 0; k < 256; k++) {
            c = k;
            for (int j = 0; j < 8; j++) {
                c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            }
            crc_table[k] = c;
        }
    }
    for (i = 0; i < n; i++) {
        crc = crc_table[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
    }
    return crc;
}

static void put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static int chunk(FILE *f, const char *type, const unsigned char *data, size_t n) {
    unsigned char head[8], tail[4];
    uint32_t crc;

    put32(head, (uint32_t)n);
    memcpy(head + 4, type, 4);
    crc = crc32_update(0xffffffffu, head + 4, 4);
    crc = crc32_update(crc, data, n) ^ 0xffffffffu;
    put32(tail, crc);
    return fwrite(head, 1, 8, f) == 8 && (n == 0 || fwrite(data, 1, n, f) == n) && fwrite(tail, 1, 4, f) == 4;
}

/* an RGB PNG of RGBA8 rows: no filtering, zlib's stored blocks (no compression) */
int gpu_write_png(const char *path, const unsigned char *rgba, int w, int h) {
    static const unsigned char signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    size_t raw_size = (size_t)h * (size_t)(1 + w * 3);
    size_t blocks = (raw_size + 65534) / 65535;
    size_t z_size = 2 + raw_size + blocks * 5 + 4;
    unsigned char *raw = malloc(raw_size), *z = malloc(z_size), ihdr[13];
    uint32_t a = 1, b = 0;
    size_t i, o = 0, done;
    FILE *f;
    int ok;

    if (raw == NULL || z == NULL) {
        free(raw);
        free(z);
        return -1;
    }
    for (int y = 0; y < h; y++) {
        unsigned char *row = raw + (size_t)y * (size_t)(1 + w * 3);

        row[0] = 0;
        for (int x = 0; x < w; x++) {
            memcpy(row + 1 + x * 3, rgba + ((size_t)y * (size_t)w + (size_t)x) * 4, 3);
        }
    }
    z[o++] = 0x78;
    z[o++] = 0x01;
    for (done = 0; done < raw_size;) {
        size_t n = raw_size - done > 65535 ? 65535 : raw_size - done;

        z[o++] = done + n == raw_size ? 1 : 0;
        z[o++] = (unsigned char)n;
        z[o++] = (unsigned char)(n >> 8);
        z[o++] = (unsigned char)~n;
        z[o++] = (unsigned char)(~n >> 8);
        memcpy(z + o, raw + done, n);
        o += n;
        done += n;
    }
    for (i = 0; i < raw_size; i++) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    put32(z + o, b << 16 | a);
    o += 4;

    put32(ihdr, (uint32_t)w);
    put32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; /* bits per channel */
    ihdr[9] = 2; /* RGB */
    ihdr[10] = ihdr[11] = ihdr[12] = 0;
    f = fopen(path, "wb");
    ok = f != NULL && fwrite(signature, 1, 8, f) == 8 && chunk(f, "IHDR", ihdr, 13) && chunk(f, "IDAT", z, o) &&
         chunk(f, "IEND", NULL, 0);
    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    free(raw);
    free(z);
    return ok ? 0 : -1;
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

    if (port_options.dump_frames == NULL || n % (unsigned int)every != 0) {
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
