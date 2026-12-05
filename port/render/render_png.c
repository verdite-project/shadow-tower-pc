/*
 * PNG files for frame dumps and the comparison harness (port/render). Host code.
 * Moved here from port/gpu/dump.c so that it outlives the M1 reference renderer.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "render_png.h"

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
int render_write_png(const char *path, const unsigned char *rgba, int w, int h) {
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
