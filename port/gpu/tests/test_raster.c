/*
 * TEMPORARY (port/gpu/README.md): unit tests of the reference renderer's
 * rasteriser and command processor against the PS1 GPU's documented rules
 * (psx-spx): the fill rule, the size limit, the drawing area and offset,
 * textures and CLUTs, blending, semi-transparency, the mask bit, fills,
 * copies and the ordering-table walk.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/memory.h>

#include "../gpu.h"

/* what the renderer takes from the rest of the port */
PortOptions port_options;
unsigned char *port_main_ram;
/* the program's data as port/platform/memory.c gives it (here: the whole test program) */
#ifdef _WIN32
#include <windows.h>
void port_image_data_range(size_t *lo, size_t *hi) {
    HMODULE self = GetModuleHandleA(NULL);
    const IMAGE_NT_HEADERS *nt =
        (const IMAGE_NT_HEADERS *)((const char *)self + ((const IMAGE_DOS_HEADER *)self)->e_lfanew);

    *lo = (size_t)self;
    *hi = *lo + nt->OptionalHeader.SizeOfImage;
}
#else
extern char __executable_start[];
extern char _end[];
void port_image_data_range(size_t *lo, size_t *hi) {
    *lo = (size_t)__executable_start;
    *hi = (size_t)_end;
}
#endif
void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

/* port/render's question to the oracle (port/include/port/render_record.h): it draws */
int render_oracle_draws(void) {
    return 1;
}

static int failures;

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);                                   \
            fprintf(stderr, __VA_ARGS__);                                                          \
            fprintf(stderr, "\n");                                                                 \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

#define PX(x, y) gpu_vram[(y) * GPU_VRAM_W + (x)]

static void reset(void) {
    unsigned int env[] = {
        0xe3000000, /* area 0,0 .. */
        0xe4000000 | 1023 | 511 << 10,
        0xe5000000, /* offset 0,0 */
        0xe1000000, /* no dither, page 0 */
        0xe2000000,
        0xe6000000,
    };

    gpu_reset();
    memset(gpu_vram, 0, GPU_VRAM_W * GPU_VRAM_H * 2);
    gpu_gp0(env, 6);
}

static unsigned int xy(int x, int y) {
    return (unsigned int)(uint16_t)x | (unsigned int)(uint16_t)y << 16;
}

static int count_nonzero(int x0, int y0, int x1, int y1) {
    int n = 0;

    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            n += PX(x, y) != 0;
        }
    }
    return n;
}

/* a flat quad covers [x0, x1) x [y0, y1): right and bottom edges are left out */
static void test_fill_rule(void) {
    unsigned int quad[] = { 0x28ffffff, xy(10, 20), xy(20, 20), xy(10, 30), xy(20, 30) };

    reset();
    gpu_gp0(quad, 5);
    CHECK(count_nonzero(0, 0, 64, 64) == 100, "a 10x10 quad covers %d pixels", count_nonzero(0, 0, 64, 64));
    CHECK(PX(10, 20) == 0x7fff && PX(19, 29) == 0x7fff, "corners in");
    CHECK(PX(20, 20) == 0 && PX(10, 30) == 0, "right and bottom edges out");
}

/* two triangles sharing an edge never draw a pixel twice (semi-transparent B+F shows it) */
static void test_shared_edge(void) {
    unsigned int quad[] = { 0x2a080808, xy(3, 1), xy(40, 7), xy(1, 33), xy(37, 41) };
    int twice = 0;

    reset();
    gpu_gp0((unsigned int[]){ 0xe1000020 }, 1); /* abr 1: B+F */
    gpu_gp0(quad, 5);
    for (int i = 0; i < 64 * GPU_VRAM_W; i++) {
        twice += gpu_vram[i] != 0 && gpu_vram[i] != 0x0421;
    }
    CHECK(twice == 0, "%d pixels drawn twice along the shared edge", twice);
}

static void test_size_limit(void) {
    unsigned int wide[] = { 0x20ffffff, xy(0, 0), xy(1024, 0), xy(0, 8) };
    unsigned int ok[] = { 0x20ffffff, xy(0, 0), xy(1023, 0), xy(0, 8) };
    unsigned int tall[] = { 0x20ffffff, xy(0, 0), xy(8, 0), xy(0, 512) };

    reset();
    gpu_gp0(wide, 4);
    gpu_gp0(tall, 4);
    CHECK(count_nonzero(0, 0, 1024, 512) == 0, "a polygon 1024 wide or 512 tall is not drawn");
    gpu_gp0(ok, 4);
    CHECK(count_nonzero(0, 0, 1024, 512) > 0, "a polygon 1023 wide is drawn");
}

static void test_area_and_offset(void) {
    unsigned int env[] = { 0xe3000000 | 100 | 50 << 10, 0xe4000000 | 109 | 59 << 10, 0xe5000000 | 100 | 50 << 11 };
    unsigned int quad[] = { 0x28ffffff, xy(-5, -5), xy(20, -5), xy(-5, 20), xy(20, 20) };

    reset();
    gpu_gp0(env, 3);
    gpu_gp0(quad, 5);
    CHECK(count_nonzero(0, 0, 256, 256) == 100, "clipped to the 10x10 area: %d", count_nonzero(0, 0, 256, 256));
    CHECK(PX(100, 50) != 0 && PX(109, 59) != 0 && PX(110, 50) == 0, "the area is inclusive");
}

/* a 4-bit texture through a CLUT; texel 0 is transparent; 0x80 leaves the texel as it is */
static void test_texture(void) {
    uint16_t clut[16] = { 0, 0x001f, 0x03e0, 0x7c00 };
    uint16_t tex[4] = { 0x3210, 0x3210, 0x3210, 0x3210 }; /* texels 0 1 2 3 0 1 2 3 ... */
    unsigned int poly[] = {
        0x2c808080,
        xy(0, 0), 0 | (unsigned int)((0 << 6) | (512 / 16)) << 16, /* clut at 512,0 */
        xy(16, 0), 16 | (unsigned int)(640 / 64) << 16, /* page at 640,0, 4-bit */
        xy(0, 1), 1u << 8,
        xy(16, 1), 16 | 1u << 8,
    };

    reset();
    PX(0, 0) = 0x1234; /* under the transparent texel */
    gpu_load_image(512, 0, 16, 1, clut);
    gpu_load_image(640, 0, 4, 1, tex);
    gpu_gp0(poly, 9);
    CHECK(PX(0, 0) == 0x1234, "texel 0 is transparent");
    CHECK(PX(1, 0) == 0x001f && PX(2, 0) == 0x03e0 && PX(3, 0) == 0x7c00, "CLUT colours: %04x %04x %04x", PX(1, 0),
        PX(2, 0), PX(3, 0));
    CHECK(PX(5, 0) == 0x001f, "u 5 is texel 1");
}

/* blending: texel * colour / 128, saturating */
static void test_modulation(void) {
    uint16_t texel = 0x4210; /* 16,16,16 */
    unsigned int rect_half[] = { 0x64404040, xy(0, 0), 0 | (unsigned int)(512 / 16) << 16, xy(1, 1) };
    unsigned int rect_double[] = { 0x64ffffff, xy(1, 0), 0 | (unsigned int)(512 / 16) << 16, xy(1, 1) };
    uint16_t clut[16] = { 0, 0 };

    reset();
    clut[0] = texel;
    gpu_load_image(512, 0, 16, 1, clut);
    /* page 640,0 holds zeros: index 0, which the CLUT maps to 16,16,16 (not transparent) */
    gpu_gp0((unsigned int[]){ 0xe1000000 | 640 / 64 }, 1);
    gpu_gp0(rect_half, 4);
    gpu_gp0(rect_double, 4);
    CHECK(PX(0, 0) == (8 | 8 << 5 | 8 << 10), "16 * 0x40 / 128 = 8: %04x", PX(0, 0));
    CHECK(PX(1, 0) == (31 | 31 << 5 | 31 << 10), "16 * 0xff / 128 saturates at 31: %04x", PX(1, 0));
}

static void test_semi_transparency(void) {
    static const uint16_t expect[4] = {
        12 | 12 << 5 | 12 << 10, /* B/2 + F/2: (16 + 8) / 2 */
        24 | 24 << 5 | 24 << 10, /* B + F */
        8 | 8 << 5 | 8 << 10, /* B - F */
        18 | 18 << 5 | 18 << 10, /* B + F/4 */
    };

    for (int abr = 0; abr < 4; abr++) {
        unsigned int tile[] = { 0x62404040, xy(0, 0), xy(1, 1) }; /* F = 8,8,8 */

        reset();
        PX(0, 0) = 16 | 16 << 5 | 16 << 10;
        gpu_gp0((unsigned int[]){ 0xe1000000 | (unsigned int)abr << 5 }, 1);
        gpu_gp0(tile, 3);
        CHECK(PX(0, 0) == expect[abr], "abr %d: %04x, not %04x", abr, PX(0, 0), expect[abr]);
    }
}

static void test_mask(void) {
    unsigned int tile[] = { 0x60ffffff, xy(0, 0), xy(2, 1) };

    reset();
    PX(1, 0) = 0x8001;
    gpu_gp0((unsigned int[]){ 0xe6000003 }, 1); /* set and check */
    gpu_gp0(tile, 3);
    CHECK(PX(0, 0) == 0xffff, "the mask bit is set: %04x", PX(0, 0));
    CHECK(PX(1, 0) == 0x8001, "a masked pixel is kept");
}

static void test_dither(void) {
    unsigned int g[] = { 0x30808080, xy(0, 0), 0x808080, xy(8, 0), 0x808080, xy(0, 8) };

    reset();
    gpu_gp0((unsigned int[]){ 0xe1000200 }, 1);
    gpu_gp0(g, 6);
    /* 128 + matrix: (0,0) -4 -> 124 >> 3 = 15; (1,0) 0 -> 16; (3,0) +1 -> 16; (0,1) +2 -> 16 */
    CHECK((PX(0, 0) & 31) == 15 && (PX(1, 0) & 31) == 16, "dithered Gouraud: %d %d", PX(0, 0) & 31, PX(1, 0) & 31);
    reset();
    gpu_gp0(g, 6);
    CHECK((PX(0, 0) & 31) == 16, "not dithered when E1h bit 9 is clear");
}

static void test_fill_and_copy(void) {
    unsigned int fill[] = { 0x02ff0000 | 0x0000ff, xy(5, 2), xy(20, 3) };

    reset();
    gpu_gp0(fill, 3);
    /* x rounds down to 0, w up to 32 */
    CHECK(PX(0, 2) == 0x7c1f && PX(31, 4) == 0x7c1f && PX(32, 2) == 0 && PX(0, 5) == 0, "fill rounding");
    gpu_move_image(0, 2, 4, 1, 100, 100);
    CHECK(PX(100, 100) == 0x7c1f && PX(104, 100) == 0, "copy");
}

/* a table in static memory: tags link the low 24 bits of the next address */
static uint32_t table[4][4];

static void test_otag(void) {
    uint32_t link1 = (uint32_t)(uintptr_t)&table[1][0] & 0xffffff;
    uint32_t link2 = (uint32_t)(uintptr_t)&table[2][0] & 0xffffff;

    reset();
    table[0][0] = link1; /* an empty entry */
    table[1][0] = 3u << 24 | link2; /* a TILE */
    table[1][1] = 0x60ffffff;
    table[1][2] = xy(7, 7);
    table[1][3] = xy(2, 2);
    table[2][0] = 0x00ffffff; /* the end */
    gpu_draw_otag(table[0]);
    CHECK(PX(7, 7) == 0x7fff && PX(8, 8) == 0x7fff && PX(9, 9) == 0, "the tile in the table is drawn");
    CHECK(gpu_stats.bad_links == 0 && gpu_stats.ambiguous_links == 0, "links: %u bad, %u ambiguous",
        gpu_stats.bad_links, gpu_stats.ambiguous_links);
}

/* 24-bit display (the movies): 3 bytes a pixel from the row's byte stream, from x in halfwords */
static void test_display_24bit(void) {
    static const unsigned short row[6] = { 0x2211, 0x4433, 0x6655, 0x8877, 0xaa99, 0xccbb };
    unsigned char rgba[4 * 4];
    int w = 0, h = 0;

    reset();
    gpu_load_image(10, 3, 6, 1, row);
    gpu_set_display(10, 3, 4, 1, 0, 1);
    gpu_set_display_enabled(1);
    CHECK(gpu_display_rgba(rgba, &w, &h) && w == 4 && h == 1, "a 4x1 display: %dx%d", w, h);
    CHECK(rgba[0] == 0x11 && rgba[1] == 0x22 && rgba[2] == 0x33 && rgba[3] == 255, "pixel 0: %02x %02x %02x",
          rgba[0], rgba[1], rgba[2]);
    CHECK(rgba[4] == 0x44 && rgba[5] == 0x55 && rgba[6] == 0x66, "pixel 1 straddles halfwords: %02x %02x %02x",
          rgba[4], rgba[5], rgba[6]);
    CHECK(rgba[12] == 0xaa && rgba[13] == 0xbb && rgba[14] == 0xcc, "pixel 3: %02x %02x %02x", rgba[12], rgba[13],
          rgba[14]);
    gpu_set_display(0, 0, 0, 0, 0, 0);
}

int main(void) {
    port_main_ram = calloc(1, PORT_MAIN_RAM_BYTES);
    test_fill_rule();
    test_shared_edge();
    test_size_limit();
    test_area_and_offset();
    test_texture();
    test_modulation();
    test_semi_transparency();
    test_mask();
    test_dither();
    test_fill_and_copy();
    test_otag();
    test_display_24bit();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    printf("all passed\n");
    return 0;
}
