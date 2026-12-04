/* Harness shim: converts PS1-layout DIVPOLYGON images to host structs and
 * back around the C RCpoly* calls, and maps primitive addresses so the OT
 * links match the emulated run. Test-only, not part of the port. */
#include <string.h>
#include "rcpoly_prims.h"

static uintptr_t g_host_base;
static uint32_t g_emu_base;

static uint32_t harness_addr(const void *p)
{
    return (g_emu_base + (uint32_t)((uintptr_t)p - g_host_base)) & 0xFFFFFFu;
}

static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

typedef char rv_size_check[sizeof(RVECTOR) == 24 ? 1 : -1];

int64_t shim_rcpoly(int kind, uint8_t *img, uint32_t emu_divp, uint8_t *prim, uint32_t prim_emu, uint32_t *ot)
{
    static DIVPOLYGON3 d3;
    static DIVPOLYGON4 d4;
    RVECTOR *rv[32];
    uint32_t rvoff[32];
    RVECTOR **pp[32];
    uint32_t ppoff[32];
    int nrv = 0, npp = 0, i, k;
    int quad = kind >= 2;
    void *ret;

    memset(&d3, 0, sizeof d3);
    memset(&d4, 0, sizeof d4);
#define RV(field, off) (rv[nrv] = &(field), rvoff[nrv++] = (off))
#define PP(field, off) (pp[npp] = &(field), ppoff[npp++] = (off))
    if (!quad) {
        d3.ndiv = rd32(img); d3.pih = rd32(img + 4); d3.piv = rd32(img + 8);
        d3.clut = rd16(img + 12); d3.tpage = rd16(img + 14);
        memcpy(&d3.rgbc, img + 16, 4);
        d3.ot = ot;
        RV(d3.r0, 24); RV(d3.r1, 48); RV(d3.r2, 72);
        for (i = 0; i < 5; i++) {
            uint32_t b = 96 + 88 * i;
            RV(d3.cr[i].r01, b); RV(d3.cr[i].r12, b + 24); RV(d3.cr[i].r20, b + 48);
            PP(d3.cr[i].r0, b + 72); PP(d3.cr[i].r1, b + 76); PP(d3.cr[i].r2, b + 80);
        }
    } else {
        d4.ndiv = rd32(img); d4.pih = rd32(img + 4); d4.piv = rd32(img + 8);
        d4.clut = rd16(img + 12); d4.tpage = rd16(img + 14);
        memcpy(&d4.rgbc, img + 16, 4);
        d4.ot = ot;
        RV(d4.r0, 24); RV(d4.r1, 48); RV(d4.r2, 72); RV(d4.r3, 96);
        for (i = 0; i < 5; i++) {
            uint32_t b = 120 + 140 * i;
            RV(d4.cr[i].r01, b); RV(d4.cr[i].r02, b + 24); RV(d4.cr[i].r31, b + 48);
            RV(d4.cr[i].r32, b + 72); RV(d4.cr[i].rc, b + 96);
            PP(d4.cr[i].r0, b + 120); PP(d4.cr[i].r1, b + 124); PP(d4.cr[i].r2, b + 128); PP(d4.cr[i].r3, b + 132);
        }
    }
    for (i = 0; i < nrv; i++)
        memcpy(rv[i], img + rvoff[i], 24);
    for (i = 0; i < npp; i++) {
        uint32_t a = rd32(img + ppoff[i]);
        *pp[i] = NULL;
        for (k = 0; k < nrv; k++)
            if (emu_divp + rvoff[k] == a)
                *pp[i] = rv[k];
    }

    g_host_base = (uintptr_t)prim;
    g_emu_base = prim_emu;
    stgte_prim_addr = harness_addr;
    switch (kind) {
    case 0: ret = RCpolyFT3((POLY_FT3 *)prim, &d3); break;
    case 1: ret = RCpolyGT3((POLY_GT3 *)prim, &d3); break;
    case 2: ret = RCpolyFT4((POLY_FT4 *)prim, &d4); break;
    default: ret = RCpolyGT4((POLY_GT4 *)prim, &d4); break;
    }

    for (i = 0; i < nrv; i++)
        memcpy(img + rvoff[i], rv[i], 24);
    for (i = 0; i < npp; i++) {
        uint32_t a = 0;
        for (k = 0; k < nrv; k++)
            if (*pp[i] == rv[k])
                a = emu_divp + rvoff[k];
        wr32(img + ppoff[i], a);
    }
    return (int64_t)((uint8_t *)ret - prim);
}

/* Struct sizes for the harness to sanity-check. */
int shim_sizes(int which)
{
    switch (which) {
    case 0: return (int)sizeof(POLY_FT3);
    case 1: return (int)sizeof(POLY_GT3);
    case 2: return (int)sizeof(POLY_FT4);
    case 3: return (int)sizeof(POLY_GT4);
    case 4: return (int)sizeof(MATRIX);
    default: return (int)sizeof(RVECTOR);
    }
}
