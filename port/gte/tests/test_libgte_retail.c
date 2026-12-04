/*
 * test_libgte_retail.c - the generated LIBGTE table block against the
 * retail executable, byte for byte. Skips (exit 0) unless ST_RETAIL_EXE
 * names the user's ST.EXE (PS-X EXE: 0x800-byte header, load address at
 * offset 0x18). Optional ST_RETAIL_VS_EXE also checks VS.EXE's copies.
 * Nothing read from the executable is stored or printed beyond offsets.
 */
#include <stdio.h>
#include <stdlib.h>

#include "libgte.h"

static unsigned char *load(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    unsigned char *buf;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (unsigned char *)malloc((size_t)*size);
    if (buf && fread(buf, 1, (size_t)*size, f) != (size_t)*size) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    return buf;
}

static uint32_t rd32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

/* Compare `count` halfwords of the image starting at halfword `from` with
 * the executable at virtual address `addr`. Returns the number that differ. */
static long compare(const unsigned char *exe, long size, uint32_t addr, size_t from, size_t count, const char *what)
{
    size_t n;
    const int16_t *img = stgte_tables_image(&n);
    uint32_t load_addr = rd32(exe + 0x18);
    long off = (long)(addr - load_addr) + 0x800, bad = 0;
    size_t i;

    if (off < 0x800 || off + (long)(2 * count) > size || from + count > n) {
        printf("FAIL %s: range outside the executable\n", what);
        return 1;
    }
    for (i = 0; i < count; i++) {
        const unsigned char *p = exe + off + 2 * i;
        uint16_t want = (uint16_t)(p[0] | (p[1] << 8));
        if ((uint16_t)img[from + i] != want) {
            if (bad < 5)
                printf("FAIL %s: halfword %zu (0x%08x) differs\n", what, i, (unsigned)(addr + 2 * i));
            bad++;
        }
    }
    printf("%s: %zu halfwords, %ld differ\n", what, count, bad);
    return bad;
}

int main(void)
{
    const char *st = getenv("ST_RETAIL_EXE");
    const char *vs = getenv("ST_RETAIL_VS_EXE");
    unsigned char *exe;
    long size, bad = 0;
    size_t n;

    if (!st || !*st) {
        printf("test_libgte_retail: ST_RETAIL_EXE not set, skipped\n");
        return 0;
    }
    exe = load(st, &size);
    if (!exe) {
        printf("FAIL cannot read %s\n", st);
        return 1;
    }
    stgte_tables_image(&n);
    /* ST.EXE: the whole block, gaps included, at 0x80081710. */
    bad += compare(exe, size, 0x80081710u, 0, n, "ST.EXE table block");
    free(exe);

    if (vs && *vs) {
        exe = load(vs, &size);
        if (!exe) {
            printf("FAIL cannot read %s\n", vs);
            return 1;
        }
        /* VS.EXE links no catan/InvSquareRoot: sin, sqrt, sincos, ratan2. */
        bad += compare(exe, size, 0x8005C158u, 0x000, 1025, "VS.EXE sin");
        bad += compare(exe, size, 0x8005C978u, 0x428, 192, "VS.EXE sqrt");
        bad += compare(exe, size, 0x8005CAF8u, 0x5B8, 8192, "VS.EXE sincos");
        bad += compare(exe, size, 0x80060AF8u, 0x25B8, 1025, "VS.EXE ratan");
        free(exe);
    }
    if (bad) {
        printf("test_libgte_retail: FAILED\n");
        return 1;
    }
    printf("test_libgte_retail: tables match\n");
    return 0;
}
