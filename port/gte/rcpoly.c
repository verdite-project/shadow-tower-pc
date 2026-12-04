/*
 * rcpoly.c - RCpolyFT3/FT4/GT3/GT4 (LIBGTE "DIVFT3A".. "DIVGT4A"):
 * recursive subdivision of a textured polygon into 4^ndiv primitives.
 *
 * Literal translation of the retail routines. The retail code keeps its
 * recursion state in divp->cr[]: level d works on cr[d] (its r0.. pointers
 * name the corners, r01.. receive the new midpoints) and stores the child
 * corner pointers into cr[d + 1] before each recursive call. That is kept
 * here (with C recursion in place of the saved return addresses), so the
 * RVECTORs and corner pointers in divp end up exactly as the retail code
 * leaves them; the `rtn` slots are not written.
 *
 * Per level, in order: cull (all corners nearer than H/2, or all beyond one
 * side of the pih x piv window centred on OFX/OFY), midpoints of position,
 * uv (and colour for GT), RTPT on the midpoints, then either four
 * primitives (last level) or four recursive calls.
 *
 * ndiv must be 1..5 (the game uses 1..3); the retail code runs off the end
 * of cr[] for larger values or 0. Here recursion stops at cr[4].
 */
#include "rcpoly_prims.h"

static uint32_t default_prim_addr(const void *prim)
{
    return (uint32_t)(uintptr_t)prim & 0xFFFFFFu;
}

StGtePrimAddrFn stgte_prim_addr = default_prim_addr;

#define CR_LEVELS 5

/* ---- shared pieces ------------------------------------------------------ */

/* `slt`/`sltu` culling. Returns nonzero when the polygon is rejected. */
static int culled(const RVECTOR *const *r, int n, uint32_t pih, uint32_t piv)
{
    int i, all;
    int32_t h2 = (int32_t)stgte_cfc2(26) >> 1; /* H sign-extended, sra 1 */
    int32_t ofx = (int32_t)stgte_cfc2(24) >> 16;
    int32_t ofy = (int32_t)stgte_cfc2(25) >> 16;
    int32_t lim;

    for (all = 1, i = 0; i < n; i++)
        all &= r[i]->sz < (uint32_t)h2;
    if (all)
        return 1;

    lim = (int32_t)((uint32_t)ofx + (pih >> 1));
    for (all = 1, i = 0; i < n; i++)
        all &= lim < r[i]->sxy.vx;
    if (all)
        return 1;
    lim = (int32_t)((uint32_t)ofx - (pih >> 1));
    for (all = 1, i = 0; i < n; i++)
        all &= r[i]->sxy.vx < lim;
    if (all)
        return 1;

    lim = (int32_t)((uint32_t)ofy + (piv >> 1));
    for (all = 1, i = 0; i < n; i++)
        all &= lim < r[i]->sxy.vy;
    if (all)
        return 1;
    lim = (int32_t)((uint32_t)ofy - (piv >> 1));
    for (all = 1, i = 0; i < n; i++)
        all &= r[i]->sxy.vy < lim;
    return all;
}

static int16_t mid16(int16_t a, int16_t b) { return (int16_t)(((int32_t)a + b) >> 1); }
static uint8_t mid8(uint8_t a, uint8_t b) { return (uint8_t)(((uint32_t)a + b) >> 1); }

static void load_v(unsigned reg, const RVECTOR *r) /* lwc2 VXYn, VZn */
{
    stgte_mtc2(reg, (uint16_t)r->v.vx | ((uint32_t)(uint16_t)r->v.vy << 16));
    stgte_mtc2(reg + 1, (uint16_t)r->v.vz | ((uint32_t)(uint16_t)r->v.pad << 16));
}

static void store_sxy(RVECTOR *r, unsigned reg) /* swc2 SXYn */
{
    uint32_t w = stgte_mfc2(reg);
    r->sxy.vx = (int16_t)w;
    r->sxy.vy = (int16_t)(w >> 16);
}

/* Link a primitive into the ordering table: *ot = addr, tag = old | len. */
#define LINK(s, divp, len)                                                  \
    do {                                                                    \
        uint32_t old_ = *(divp)->ot;                                        \
        *(divp)->ot = stgte_prim_addr(s) & 0xFFFFFFu;                       \
        (s)->tag = old_ | ((uint32_t)(len) << 24);                          \
    } while (0)

/* ---- triangles ---------------------------------------------------------- */

static POLY_FT3 *emit_ft3(POLY_FT3 *s, DIVPOLYGON3 *divp, const RVECTOR *a, const RVECTOR *b, const RVECTOR *c)
{
    s->u0 = a->uv[0];
    s->v0 = a->uv[1];
    s->clut = divp->clut;
    s->u1 = b->uv[0];
    s->v1 = b->uv[1];
    s->tpage = divp->tpage;
    s->u2 = c->uv[0];
    s->v2 = c->uv[1];
    s->pad1 = 0;
    s->r0 = divp->rgbc.r;
    s->g0 = divp->rgbc.g;
    s->b0 = divp->rgbc.b;
    s->code = divp->rgbc.cd;
    s->x0 = a->sxy.vx;
    s->y0 = a->sxy.vy;
    s->x1 = b->sxy.vx;
    s->y1 = b->sxy.vy;
    s->x2 = c->sxy.vx;
    s->y2 = c->sxy.vy;
    LINK(s, divp, 7);
    return s + 1;
}

static POLY_GT3 *emit_gt3(POLY_GT3 *s, DIVPOLYGON3 *divp, RVECTOR *a, const RVECTOR *b, const RVECTOR *c)
{
    s->u0 = a->uv[0];
    s->v0 = a->uv[1];
    s->clut = divp->clut;
    s->u1 = b->uv[0];
    s->v1 = b->uv[1];
    s->tpage = divp->tpage;
    s->u2 = c->uv[0];
    s->v2 = c->uv[1];
    s->pad2 = 0;
    a->c.cd = divp->rgbc.cd; /* the retail code stores the code into the corner */
    s->x0 = a->sxy.vx;
    s->y0 = a->sxy.vy;
    s->x1 = b->sxy.vx;
    s->y1 = b->sxy.vy;
    s->x2 = c->sxy.vx;
    s->y2 = c->sxy.vy;
    LINK(s, divp, 9);
    s->r0 = a->c.r;
    s->g0 = a->c.g;
    s->b0 = a->c.b;
    s->code = a->c.cd;
    s->r1 = b->c.r;
    s->g1 = b->c.g;
    s->b1 = b->c.b;
    s->p1 = b->c.cd;
    s->r2 = c->c.r;
    s->g2 = c->c.g;
    s->b2 = c->c.b;
    s->p2 = c->c.cd;
    return s + 1;
}

/* One level of DIVFT3A/DIVGT3A on divp->cr[d]. gouraud selects GT3. */
static void *div3(void *s, DIVPOLYGON3 *divp, int d, int gouraud)
{
    CRVECTOR3 *cr = &divp->cr[d];
    RVECTOR *r0 = cr->r0, *r1 = cr->r1, *r2 = cr->r2;
    const RVECTOR *corner[3];

    corner[0] = r0;
    corner[1] = r1;
    corner[2] = r2;
    if (culled(corner, 3, divp->pih, divp->piv))
        return s;

    cr->r01.v.vx = mid16(r0->v.vx, r1->v.vx);
    cr->r12.v.vx = mid16(r1->v.vx, r2->v.vx);
    cr->r20.v.vx = mid16(r2->v.vx, r0->v.vx);
    cr->r01.v.vy = mid16(r0->v.vy, r1->v.vy);
    cr->r12.v.vy = mid16(r1->v.vy, r2->v.vy);
    cr->r20.v.vy = mid16(r2->v.vy, r0->v.vy);
    cr->r01.v.vz = mid16(r0->v.vz, r1->v.vz);
    cr->r12.v.vz = mid16(r1->v.vz, r2->v.vz);
    cr->r20.v.vz = mid16(r2->v.vz, r0->v.vz);
    load_v(0, &cr->r01);
    load_v(2, &cr->r12);
    load_v(4, &cr->r20);
    stgte_command(STGTE_RTPT);
    {
        int k;
        for (k = 0; k < 2; k++) {
            cr->r01.uv[k] = mid8(r0->uv[k], r1->uv[k]);
            cr->r12.uv[k] = mid8(r1->uv[k], r2->uv[k]);
            cr->r20.uv[k] = mid8(r2->uv[k], r0->uv[k]);
        }
    }
    if (gouraud) {
        cr->r01.c.r = mid8(r0->c.r, r1->c.r);
        cr->r12.c.r = mid8(r1->c.r, r2->c.r);
        cr->r20.c.r = mid8(r2->c.r, r0->c.r);
        cr->r01.c.g = mid8(r0->c.g, r1->c.g);
        cr->r12.c.g = mid8(r1->c.g, r2->c.g);
        cr->r20.c.g = mid8(r2->c.g, r0->c.g);
        cr->r01.c.b = mid8(r0->c.b, r1->c.b);
        cr->r12.c.b = mid8(r1->c.b, r2->c.b);
        cr->r20.c.b = mid8(r2->c.b, r0->c.b);
    }

    if ((uint32_t)(d + 1) == divp->ndiv || d + 1 >= CR_LEVELS) {
        store_sxy(&cr->r01, 12);
        store_sxy(&cr->r12, 13);
        store_sxy(&cr->r20, 14);
        if (gouraud) {
            POLY_GT3 *p = (POLY_GT3 *)s;
            p = emit_gt3(p, divp, cr->r1, &cr->r12, &cr->r01);
            p = emit_gt3(p, divp, &cr->r01, &cr->r12, &cr->r20);
            p = emit_gt3(p, divp, cr->r0, &cr->r01, &cr->r20);
            p = emit_gt3(p, divp, cr->r2, &cr->r20, &cr->r12);
            return p;
        } else {
            POLY_FT3 *p = (POLY_FT3 *)s;
            p = emit_ft3(p, divp, cr->r1, &cr->r12, &cr->r01);
            p = emit_ft3(p, divp, &cr->r01, &cr->r12, &cr->r20);
            p = emit_ft3(p, divp, cr->r0, &cr->r01, &cr->r20);
            p = emit_ft3(p, divp, cr->r2, &cr->r20, &cr->r12);
            return p;
        }
    }

    cr->r01.sz = stgte_mfc2(17);
    cr->r12.sz = stgte_mfc2(18);
    cr->r20.sz = stgte_mfc2(19);
    store_sxy(&cr->r01, 12);
    store_sxy(&cr->r12, 13);
    store_sxy(&cr->r20, 14);
    {
        CRVECTOR3 *ch = &divp->cr[d + 1];
        ch->r0 = cr->r0;
        ch->r1 = &cr->r01;
        ch->r2 = &cr->r20;
        s = div3(s, divp, d + 1, gouraud);
        ch->r0 = cr->r1;
        ch->r1 = &cr->r12;
        ch->r2 = &cr->r01;
        s = div3(s, divp, d + 1, gouraud);
        ch->r0 = cr->r2;
        ch->r1 = &cr->r20;
        ch->r2 = &cr->r12;
        s = div3(s, divp, d + 1, gouraud);
        ch->r0 = &cr->r01;
        ch->r1 = &cr->r12;
        ch->r2 = &cr->r20;
        s = div3(s, divp, d + 1, gouraud);
    }
    return s;
}

uint32_t *RCpolyFT3(POLY_FT3 *s, DIVPOLYGON3 *divp)
{
    return (uint32_t *)div3(s, divp, 0, 0);
}

uint32_t *RCpolyGT3(POLY_GT3 *s, DIVPOLYGON3 *divp)
{
    return (uint32_t *)div3(s, divp, 0, 1);
}

/* ---- quadrangles -------------------------------------------------------- */

static POLY_FT4 *emit_ft4(POLY_FT4 *s, DIVPOLYGON4 *divp, const RVECTOR *a, const RVECTOR *b, const RVECTOR *c, const RVECTOR *e)
{
    s->u0 = a->uv[0];
    s->v0 = a->uv[1];
    s->clut = divp->clut;
    s->u1 = b->uv[0];
    s->v1 = b->uv[1];
    s->tpage = divp->tpage;
    s->u2 = c->uv[0];
    s->v2 = c->uv[1];
    s->pad1 = 0;
    s->u3 = e->uv[0];
    s->v3 = e->uv[1];
    s->pad2 = 0;
    s->r0 = divp->rgbc.r;
    s->g0 = divp->rgbc.g;
    s->b0 = divp->rgbc.b;
    s->code = divp->rgbc.cd;
    s->x0 = a->sxy.vx;
    s->y0 = a->sxy.vy;
    s->x1 = b->sxy.vx;
    s->y1 = b->sxy.vy;
    s->x2 = c->sxy.vx;
    s->y2 = c->sxy.vy;
    s->x3 = e->sxy.vx;
    s->y3 = e->sxy.vy;
    LINK(s, divp, 9);
    return s + 1;
}

static POLY_GT4 *emit_gt4(POLY_GT4 *s, DIVPOLYGON4 *divp, RVECTOR *a, const RVECTOR *b, const RVECTOR *c, const RVECTOR *e)
{
    s->u0 = a->uv[0];
    s->v0 = a->uv[1];
    s->clut = divp->clut;
    s->u1 = b->uv[0];
    s->v1 = b->uv[1];
    s->tpage = divp->tpage;
    s->u2 = c->uv[0];
    s->v2 = c->uv[1];
    s->pad2 = 0;
    s->u3 = e->uv[0];
    s->v3 = e->uv[1];
    s->pad3 = 0;
    a->c.cd = divp->rgbc.cd;
    s->x0 = a->sxy.vx;
    s->y0 = a->sxy.vy;
    s->x1 = b->sxy.vx;
    s->y1 = b->sxy.vy;
    s->x2 = c->sxy.vx;
    s->y2 = c->sxy.vy;
    s->x3 = e->sxy.vx;
    s->y3 = e->sxy.vy;
    LINK(s, divp, 12);
    s->r0 = a->c.r;
    s->g0 = a->c.g;
    s->b0 = a->c.b;
    s->code = a->c.cd;
    s->r1 = b->c.r;
    s->g1 = b->c.g;
    s->b1 = b->c.b;
    s->p1 = b->c.cd;
    s->r2 = c->c.r;
    s->g2 = c->c.g;
    s->b2 = c->c.b;
    s->p2 = c->c.cd;
    s->r3 = e->c.r;
    s->g3 = e->c.g;
    s->b3 = e->c.b;
    s->p3 = e->c.cd;
    return s + 1;
}

/* Midpoints of one byte/halfword lane over the quad: r01, r02, r31, r32
 * are edge midpoints, rc the centre. */
#define QUAD_MIDS(cr, a, b, c, e, field, T, mid2)                              \
    do {                                                                    \
        (cr)->r02.field = mid2((a)->field, (c)->field);                     \
        (cr)->r31.field = mid2((e)->field, (b)->field);                     \
        (cr)->r01.field = mid2((a)->field, (b)->field);                     \
        (cr)->r32.field = mid2((e)->field, (c)->field);                     \
        (cr)->rc.field = (T)(((int32_t)(a)->field + (b)->field + (e)->field + (c)->field) >> 2); \
    } while (0)

static void *div4(void *s, DIVPOLYGON4 *divp, int d, int gouraud)
{
    CRVECTOR4 *cr = &divp->cr[d];
    RVECTOR *r0 = cr->r0, *r1 = cr->r1, *r2 = cr->r2, *r3 = cr->r3;
    const RVECTOR *corner[4];
    int leaf;

    corner[0] = r0;
    corner[1] = r1;
    corner[2] = r2;
    corner[3] = r3;
    if (culled(corner, 4, divp->pih, divp->piv))
        return s;

    QUAD_MIDS(cr, r0, r1, r2, r3, v.vx, int16_t, mid16);
    QUAD_MIDS(cr, r0, r1, r2, r3, v.vy, int16_t, mid16);
    QUAD_MIDS(cr, r0, r1, r2, r3, v.vz, int16_t, mid16);
    load_v(0, &cr->r01);
    load_v(2, &cr->r02);
    load_v(4, &cr->rc);
    stgte_command(STGTE_RTPT);
    QUAD_MIDS(cr, r0, r1, r2, r3, uv[0], uint8_t, mid8);
    store_sxy(&cr->r01, 12);
    store_sxy(&cr->r02, 13);
    store_sxy(&cr->rc, 14);
    cr->r01.sz = stgte_mfc2(17);
    cr->r02.sz = stgte_mfc2(18);
    cr->rc.sz = stgte_mfc2(19);
    load_v(0, &cr->r31);
    load_v(2, &cr->r32);
    stgte_command(STGTE_RTPT);
    QUAD_MIDS(cr, r0, r1, r2, r3, uv[1], uint8_t, mid8);
    if (gouraud) {
        QUAD_MIDS(cr, r0, r1, r2, r3, c.r, uint8_t, mid8);
        QUAD_MIDS(cr, r0, r1, r2, r3, c.g, uint8_t, mid8);
        QUAD_MIDS(cr, r0, r1, r2, r3, c.b, uint8_t, mid8);
        store_sxy(&cr->r31, 12);
        store_sxy(&cr->r32, 13);
        cr->r31.sz = stgte_mfc2(17);
        cr->r32.sz = stgte_mfc2(18);
    }

    leaf = (uint32_t)(d + 1) == divp->ndiv || d + 1 >= CR_LEVELS;
    if (leaf) {
        if (!gouraud) {
            store_sxy(&cr->r31, 12);
            store_sxy(&cr->r32, 13);
        }
        if (gouraud) {
            POLY_GT4 *p = (POLY_GT4 *)s;
            p = emit_gt4(p, divp, cr->r0, &cr->r01, &cr->r02, &cr->rc);
            p = emit_gt4(p, divp, cr->r1, &cr->r31, &cr->r01, &cr->rc);
            p = emit_gt4(p, divp, cr->r2, &cr->r02, &cr->r32, &cr->rc);
            p = emit_gt4(p, divp, cr->r3, &cr->r32, &cr->r31, &cr->rc);
            return p;
        } else {
            POLY_FT4 *p = (POLY_FT4 *)s;
            p = emit_ft4(p, divp, cr->r0, &cr->r01, &cr->r02, &cr->rc);
            p = emit_ft4(p, divp, cr->r1, &cr->r31, &cr->r01, &cr->rc);
            p = emit_ft4(p, divp, cr->r2, &cr->r02, &cr->r32, &cr->rc);
            p = emit_ft4(p, divp, cr->r3, &cr->r32, &cr->r31, &cr->rc);
            return p;
        }
    }

    if (!gouraud) {
        store_sxy(&cr->r31, 12);
        store_sxy(&cr->r32, 13);
        cr->r31.sz = stgte_mfc2(17);
        cr->r32.sz = stgte_mfc2(18);
    }
    {
        CRVECTOR4 *ch = &divp->cr[d + 1];
        ch->r0 = cr->r0;
        ch->r1 = &cr->r01;
        ch->r2 = &cr->r02;
        ch->r3 = &cr->rc;
        s = div4(s, divp, d + 1, gouraud);
        ch->r0 = cr->r1;
        ch->r1 = &cr->r31;
        ch->r2 = &cr->r01;
        ch->r3 = &cr->rc;
        s = div4(s, divp, d + 1, gouraud);
        ch->r0 = cr->r2;
        ch->r1 = &cr->r02;
        ch->r2 = &cr->r32;
        ch->r3 = &cr->rc;
        s = div4(s, divp, d + 1, gouraud);
        ch->r0 = cr->r3;
        ch->r1 = &cr->r32;
        ch->r2 = &cr->r31;
        ch->r3 = &cr->rc;
        s = div4(s, divp, d + 1, gouraud);
    }
    return s;
}

uint32_t *RCpolyFT4(POLY_FT4 *s, DIVPOLYGON4 *divp)
{
    return (uint32_t *)div4(s, divp, 0, 0);
}

uint32_t *RCpolyGT4(POLY_GT4 *s, DIVPOLYGON4 *divp)
{
    return (uint32_t *)div4(s, divp, 0, 1);
}
