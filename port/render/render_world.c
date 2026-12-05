/*
 * The native world (M2c): the R_EMIT_WORLD emitter (port/include/port/render_world.h; recorded by
 * game/render/st_render_world.c). docs/M2_WORLD.md is the guide. Host code.
 *
 * Two ways to draw the same record:
 *
 * - Modern (default): each visible block's faces once, in camera space (R_SPACE_VIEW) from the
 *   model-space vertices, the block's quarter turn and the camera, in float: the GPU projects them
 *   with perspective-correct texturing, a depth buffer and near-plane clipping. No subdivision (it
 *   only hid affine warping), no near-face drop, back faces culled in 3D. The light is retail's,
 *   per face (FT) or corner (GT), computed with the GTE's integer NCCS; the depth cue (fog) and the
 *   tints are retail's formulas per pixel (R_PRIM_FOG, RFog), on every block, so the bands retail
 *   switched between (fogged near drawers, unfogged far ones) no longer pop.
 *
 * - PS1 look (--ps1-look, and the comparison with the oracle): a replay of the retail drawers in
 *   integer arithmetic, so the picture matches the oracle: the GTE's RTPT (with its UNR divide and
 *   saturations) on the recorded camera translations, world_project_parts' depth-cue values (with
 *   their 16-bit wraps and the RTPS-only cap), the eight face drawers' culling, OT keys, lighting
 *   (NCCS, NCCT, NCDS, DPCS) and tints, the RCpoly subdivision of large near faces, and the GPU's
 *   oversize-triangle drop. The faces come out as screen-space primitives in the drawers' order.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <port/render_world.h>
#include "render.h"

/* ---- the record ------------------------------------------------------------------------------- */

typedef struct {
    const RWorldView *w;
    const unsigned char *base;
    const RWorldBlock *blocks;
    const RWorldMesh *meshes;
} World;

static int world_open(const RChunk *chunk, World *o) {
    const RWorldView *w = render_chunk_payload(chunk);

    if (chunk->size < sizeof *w || w->size > chunk->size) {
        return 0;
    }
    o->w = w;
    o->base = (const unsigned char *)w;
    o->blocks = (const RWorldBlock *)(const void *)(o->base + w->blocks);
    o->meshes = (const RWorldMesh *)(const void *)(o->base + w->meshes);
    return 1;
}

static const RWorldVec *mesh_vertex(const World *o, const RWorldMesh *m, unsigned offset) {
    return (const RWorldVec *)(const void *)(o->base + m->vertices + offset);
}

static const RWorldVec *mesh_normal(const World *o, const RWorldMesh *m, unsigned offset) {
    static const RWorldVec none = { 0, 0, 0, 0 };

    if (offset + 8u > (unsigned)m->n_normals * 8u) {
        return &none;
    }
    return (const RWorldVec *)(const void *)(o->base + m->normals + offset);
}

/* the face arrays, in the record's order (FT3, FT4, GT3, GT4) */
static const RWorldFT3 *faces_ft3(const World *o, const RWorldMesh *m) {
    return (const RWorldFT3 *)(const void *)(o->base + m->faces);
}
static const RWorldFT4 *faces_ft4(const World *o, const RWorldMesh *m) {
    return (const RWorldFT4 *)(const void *)(faces_ft3(o, m) + m->n_ft3);
}
static const RWorldGT3 *faces_gt3(const World *o, const RWorldMesh *m) {
    return (const RWorldGT3 *)(const void *)(faces_ft4(o, m) + m->n_ft4);
}
static const RWorldGT4 *faces_gt4(const World *o, const RWorldMesh *m) {
    return (const RWorldGT4 *)(const void *)(faces_gt3(o, m) + m->n_gt3);
}

/* ---- the GTE's colour arithmetic (exact; port/gte/gte.c) ---------------------------------------- */

static int64_t clamp64(int64_t v, int64_t lo, int64_t hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

/* the light stages of NCS/NCCS/NCDS (lm = 1): IR = LLM * N, then IR = BK + LCM * IR */
static void light_ir(const RWorldView *w, int turn, const RWorldVec *n, int ir[3]) {
    const short (*llm)[3] = w->llm[turn & 3];
    int t[3], i;

    for (i = 0; i < 3; i++) {
        int64_t acc = (int64_t)llm[i][0] * n->x + (int64_t)llm[i][1] * n->y + (int64_t)llm[i][2] * n->z;

        t[i] = (int)clamp64(acc >> 12, 0, 0x7fff);
    }
    for (i = 0; i < 3; i++) {
        int64_t acc = ((int64_t)w->bk[i] << 12) + (int64_t)w->lcm[i][0] * t[0] + (int64_t)w->lcm[i][1] * t[1] +
                      (int64_t)w->lcm[i][2] * t[2];

        ir[i] = (int)clamp64(acc >> 12, 0, 0x7fff);
    }
}

/* NCCS/NCCT: the lit colour */
static void gte_nccs(const RWorldView *w, int turn, const RWorldVec *n, const uint8_t rgb[3], uint8_t out[3]) {
    int ir[3], i;

    light_ir(w, turn, n, ir);
    for (i = 0; i < 3; i++) {
        int64_t mac = ((int64_t)rgb[i] * ir[i] << 4) >> 12;

        out[i] = (uint8_t)clamp64(mac >> 4, 0, 255);
    }
}

/* the depth-cue interpolation of NCDS/DPCS: in + (FC << 12 - in) * IR0, from 44-bit pre-shift values */
static void gte_interpolate(const RWorldView *w, const int64_t in[3], int ir0, uint8_t out[3]) {
    int i;

    for (i = 0; i < 3; i++) {
        int64_t d = ((int64_t)w->fc[i] << 12) - in[i];
        int64_t ir = clamp64(d >> 12, -0x8000, 0x7fff);
        int64_t mac = (ir * ir0 + in[i]) >> 12;

        out[i] = (uint8_t)clamp64(mac >> 4, 0, 255);
    }
}

static void gte_ncds(const RWorldView *w, int turn, const RWorldVec *n, const uint8_t rgb[3], int ir0, uint8_t out[3]) {
    int ir[3], i;
    int64_t in[3];

    light_ir(w, turn, n, ir);
    for (i = 0; i < 3; i++) {
        in[i] = (int64_t)rgb[i] * ir[i] << 4;
    }
    gte_interpolate(w, in, ir0, out);
}

static void gte_dpcs(const RWorldView *w, const uint8_t rgb[3], int ir0, uint8_t out[3]) {
    int64_t in[3];
    int i;

    for (i = 0; i < 3; i++) {
        in[i] = (int64_t)rgb[i] << 16;
    }
    gte_interpolate(w, in, ir0, out);
}

/* the near drawers' tints (world_*_tint_a/b) */
static void world_tint(int mode, uint8_t c[3]) {
    if (mode & R_WORLD_TINT_A) {
        if (c[2] > 85) {
            c[2] = 85;
        }
        c[0] = (uint8_t)(c[2] * 3);
        c[1] = (uint8_t)(c[2] * 2);
    } else if (mode & R_WORLD_TINT_B) {
        if (c[0] > 85) {
            c[0] = 85;
        }
        c[2] = (uint8_t)(c[0] * 3);
        c[1] = (uint8_t)(c[0] * 3);
    }
}

/* ---- the PS1 look: the retail drawers replayed ---------------------------------------------------- */

/* the GTE's RTPS/RTPT divide (port/gte/gte.c stgte_divide): min(0x1FFFF, H * 0x20000 / SZ3 rounded)
 * through the UNR table and a Newton-Raphson step */
static unsigned gte_divide(unsigned h, unsigned sz3) {
    static uint8_t table[0x101];
    static int ready;
    int z = 0;
    uint64_t n, d, u, q;

    h &= 0xffff;
    sz3 &= 0xffff;
    if (h >= sz3 * 2) {
        return 0x1ffff;
    }
    if (!ready) {
        int i;

        for (i = 0; i < 0x101; i++) {
            int v = (0x40000 / (i + 0x100) + 1) / 2 - 0x101;

            table[i] = (uint8_t)(v < 0 ? 0 : v);
        }
        ready = 1;
    }
    while (!((sz3 << z) & 0x8000)) {
        z++;
    }
    n = (uint64_t)h << z;
    d = (uint64_t)sz3 << z;
    u = (uint64_t)table[(d - 0x7fc0) >> 7] + 0x101;
    d = (0x2000080 - d * u) >> 8;
    d = (0x0000080 + d * u) >> 8;
    q = (n * d + 0x8000) >> 16;
    return q > 0x1ffff ? 0x1ffff : (unsigned)q;
}

/* RTPS on one vertex with the block's rotation (a quarter turn of the view) and translation */
typedef struct {
    const short (*m)[3];
    const int *tr;
    unsigned h;
    int ofx, ofy;
} PsXform;

static void ps_rtp(const PsXform *x, int vx, int vy, int vz, int *sx, int *sy, unsigned *sz) {
    int64_t acc[3];
    int ir1, ir2, i;
    unsigned q;

    for (i = 0; i < 3; i++) {
        acc[i] = ((int64_t)x->tr[i] << 12) + (int64_t)x->m[i][0] * vx + (int64_t)x->m[i][1] * vy +
                 (int64_t)x->m[i][2] * vz;
    }
    ir1 = (int)clamp64(acc[0] >> 12, -0x8000, 0x7fff);
    ir2 = (int)clamp64(acc[1] >> 12, -0x8000, 0x7fff);
    *sz = (unsigned)clamp64(acc[2] >> 12, 0, 0xffff);
    q = gte_divide(x->h, *sz);
    *sx = (int)clamp64(((int64_t)q * ir1 + x->ofx) >> 16, -0x400, 0x3ff);
    *sy = (int)clamp64(((int64_t)q * ir2 + x->ofy) >> 16, -0x400, 0x3ff);
}

/* a transformed vertex as world_project_parts leaves it (MeshVertex: sxy, z and p are 16-bit) */
typedef struct {
    short sx, sy, z, p;
} PsVertex;

static PsVertex *ps_verts;
static int ps_cap;

/* the GTE's NCLIP */
static int ps_nclip(const PsVertex *a, const PsVertex *b, const PsVertex *c) {
    int64_t v = (int64_t)a->sx * b->sy + (int64_t)b->sx * c->sy + (int64_t)c->sx * a->sy - (int64_t)a->sx * c->sy -
                (int64_t)b->sx * a->sy - (int64_t)c->sx * b->sy;

    return (int)(int32_t)v;
}

typedef struct {
    RDrawList *out;
    const World *o;
    const RWorldBlock *b;
    PsXform x;
    int ot_key;
    r_u16 tpage, clut;
    int semi, raw, abr;
    int ofs_x, ofs_y; /* the drawing offset: the GPU adds it and wraps the sum to 11 bits */
} PsFace;

/* one screen-space triangle or quad as the GPU gets it; the GPU skips a triangle whose bounding box
 * is 1024 or more pixels wide or 512 or more high (port/gpu/raster.c), so a quad may lose a half */
static int ps_too_large(const int *x, const int *y, int a, int b, int c) {
    int x0 = x[a], x1 = x[a], y0 = y[a], y1 = y[a];

    x0 = x[b] < x0 ? x[b] : x0;
    x0 = x[c] < x0 ? x[c] : x0;
    x1 = x[b] > x1 ? x[b] : x1;
    x1 = x[c] > x1 ? x[c] : x1;
    y0 = y[b] < y0 ? y[b] : y0;
    y0 = y[c] < y0 ? y[c] : y0;
    y1 = y[b] > y1 ? y[b] : y1;
    y1 = y[c] > y1 ? y[c] : y1;
    return x1 - x0 >= 1024 || y1 - y0 >= 512;
}

static void ps_put(const PsFace *f, int n, const int *idx, const int *x, const int *y, const uint8_t (*uv)[2],
    const uint8_t (*c)[3], int gouraud) {
    RPrim *p = render_list_add(f->out, R_PATH_WORLD);
    int k;

    if (p == NULL) {
        return;
    }
    p->flags = R_PRIM_TEXTURED | (n == 4 ? R_PRIM_QUAD : 0) | (gouraud ? R_PRIM_GOURAUD : 0) |
               (f->raw ? R_PRIM_RAW : 0) | (f->semi ? R_PRIM_SEMI : 0);
    p->space = R_SPACE_SCREEN;
    p->layer = R_LAYER_SCENE;
    p->abr = (r_u8)f->abr;
    p->tpage = f->tpage;
    p->clut = f->clut;
    p->ot_key = f->ot_key;
    for (k = 0; k < n; k++) {
        RVertex *v = &p->v[k];
        int i = idx[k];

        v->x = (float)x[i];
        v->y = (float)y[i];
        v->z = 0.0f;
        v->u = (float)uv[i][0];
        v->v = (float)uv[i][1];
        v->r = c[gouraud ? i : idx[0]][0];
        v->g = c[gouraud ? i : idx[0]][1];
        v->b = c[gouraud ? i : idx[0]][2];
        v->a = 0;
    }
}

/* a primitive of n (3 or 4) corners; c holds n colours (gouraud) or one */
static void ps_emit(const PsFace *f, int n, const int *x, const int *y, const uint8_t (*uv)[2], const uint8_t (*c)[3],
    int gouraud) {
    static const int tri0[3] = { 0, 1, 2 }, tri1[3] = { 1, 2, 3 }, quad[4] = { 0, 1, 2, 3 };
    int wx[4], wy[4], k, big0, big1;

    /* the GPU's vertex: (the coordinate + the drawing offset) as an 11-bit signed number, so a corner the GTE
     * saturated far off screen can wrap to the other side in one of the two buffers (port/gpu/gp0.c) */
    for (k = 0; k < n; k++) {
        wx[k] = (int)((unsigned)(x[k] + f->ofs_x) << 21) / (1 << 21) - f->ofs_x;
        wy[k] = (int)((unsigned)(y[k] + f->ofs_y) << 21) / (1 << 21) - f->ofs_y;
    }
    x = wx;
    y = wy;
    big0 = ps_too_large(x, y, 0, 1, 2);
    big1 = n == 4 && ps_too_large(x, y, 1, 2, 3);

    if (n == 4 && !big0 && !big1) {
        ps_put(f, 4, quad, x, y, uv, c, gouraud);
        return;
    }
    if (!big0) {
        ps_put(f, 3, tri0, x, y, uv, c, gouraud);
    }
    if (n == 4 && !big1) {
        ps_put(f, 3, tri1, x, y, uv, c, gouraud);
    }
}

/* RCpoly's division vertex (port/gte/rcpoly.c RVECTOR) */
typedef struct {
    short vx, vy, vz;
    uint8_t u, v;
    uint8_t c[3];
    int sx, sy;
    uint32_t sz;
} DivVertex;

static int div_culled(const PsFace *f, const DivVertex *const *r, int n) {
    int32_t h2 = (int32_t)(int16_t)f->x.h >> 1;
    int32_t ofx = f->x.ofx >> 16, ofy = f->x.ofy >> 16;
    int i, all;

    for (all = 1, i = 0; i < n; i++) {
        all &= r[i]->sz < (uint32_t)h2;
    }
    if (all) {
        return 1;
    }
    for (all = 1, i = 0; i < n; i++) {
        all &= ofx + 160 < r[i]->sx;
    }
    if (all) {
        return 1;
    }
    for (all = 1, i = 0; i < n; i++) {
        all &= r[i]->sx < ofx - 160;
    }
    if (all) {
        return 1;
    }
    for (all = 1, i = 0; i < n; i++) {
        all &= ofy + 120 < r[i]->sy;
    }
    if (all) {
        return 1;
    }
    for (all = 1, i = 0; i < n; i++) {
        all &= r[i]->sy < ofy - 120;
    }
    return all;
}

static short mid16(short a, short b) {
    return (short)(((int)a + b) >> 1);
}
static uint8_t mid8(uint8_t a, uint8_t b) {
    return (uint8_t)((a + b) >> 1);
}

static void div_mid(const PsFace *f, DivVertex *m, const DivVertex *a, const DivVertex *b, int project) {
    int k;

    m->vx = mid16(a->vx, b->vx);
    m->vy = mid16(a->vy, b->vy);
    m->vz = mid16(a->vz, b->vz);
    m->u = mid8(a->u, b->u);
    m->v = mid8(a->v, b->v);
    for (k = 0; k < 3; k++) {
        m->c[k] = mid8(a->c[k], b->c[k]);
    }
    {
        unsigned sz;

        ps_rtp(&f->x, m->vx, m->vy, m->vz, &m->sx, &m->sy, &sz);
        if (project) {
            m->sz = sz;
        }
    }
}

static void div_emit(const PsFace *f, int n, const DivVertex *const *r) {
    int x[4], y[4], k;
    uint8_t uv[4][2], c[4][3];

    for (k = 0; k < n; k++) {
        x[k] = r[k]->sx;
        y[k] = r[k]->sy;
        uv[k][0] = r[k]->u;
        uv[k][1] = r[k]->v;
        memcpy(c[k], r[k]->c, 3);
    }
    ps_emit(f, n, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
}

/* DIVGT3A: four triangles per level */
static void div3(const PsFace *f, int d, int ndiv, const DivVertex *r0, const DivVertex *r1, const DivVertex *r2) {
    const DivVertex *corner[3] = { r0, r1, r2 };
    DivVertex r01, r12, r20;
    int leaf = d + 1 == ndiv || d + 1 >= 5;

    if (div_culled(f, corner, 3)) {
        return;
    }
    div_mid(f, &r01, r0, r1, !leaf);
    div_mid(f, &r12, r1, r2, !leaf);
    div_mid(f, &r20, r2, r0, !leaf);
    if (leaf) {
        const DivVertex *t0[3] = { r1, &r12, &r01 }, *t1[3] = { &r01, &r12, &r20 }, *t2[3] = { r0, &r01, &r20 },
                        *t3[3] = { r2, &r20, &r12 };

        div_emit(f, 3, t0);
        div_emit(f, 3, t1);
        div_emit(f, 3, t2);
        div_emit(f, 3, t3);
        return;
    }
    div3(f, d + 1, ndiv, r0, &r01, &r20);
    div3(f, d + 1, ndiv, r1, &r12, &r01);
    div3(f, d + 1, ndiv, r2, &r20, &r12);
    div3(f, d + 1, ndiv, &r01, &r12, &r20);
}

/* DIVGT4A: four quads per level (corners 0..3, 3 opposite 0) */
static void div4(const PsFace *f, int d, int ndiv, const DivVertex *r0, const DivVertex *r1, const DivVertex *r2,
    const DivVertex *r3) {
    const DivVertex *corner[4] = { r0, r1, r2, r3 };
    DivVertex r01, r02, r31, r32, rc;
    int k;

    if (div_culled(f, corner, 4)) {
        return;
    }
    div_mid(f, &r01, r0, r1, 1);
    div_mid(f, &r02, r0, r2, 1);
    div_mid(f, &r31, r3, r1, 1);
    div_mid(f, &r32, r3, r2, 1);
    rc.vx = (short)(((int)r0->vx + r1->vx + r3->vx + r2->vx) >> 2);
    rc.vy = (short)(((int)r0->vy + r1->vy + r3->vy + r2->vy) >> 2);
    rc.vz = (short)(((int)r0->vz + r1->vz + r3->vz + r2->vz) >> 2);
    rc.u = (uint8_t)((r0->u + r1->u + r3->u + r2->u) >> 2);
    rc.v = (uint8_t)((r0->v + r1->v + r3->v + r2->v) >> 2);
    for (k = 0; k < 3; k++) {
        rc.c[k] = (uint8_t)((r0->c[k] + r1->c[k] + r3->c[k] + r2->c[k]) >> 2);
    }
    ps_rtp(&f->x, rc.vx, rc.vy, rc.vz, &rc.sx, &rc.sy, &rc.sz);
    if (d + 1 == ndiv || d + 1 >= 5) {
        const DivVertex *q0[4] = { r0, &r01, &r02, &rc }, *q1[4] = { r1, &r31, &r01, &rc },
                        *q2[4] = { r2, &r02, &r32, &rc }, *q3[4] = { r3, &r32, &r31, &rc };

        div_emit(f, 4, q0);
        div_emit(f, 4, q1);
        div_emit(f, 4, q2);
        div_emit(f, 4, q3);
        return;
    }
    div4(f, d + 1, ndiv, r0, &r01, &r02, &rc);
    div4(f, d + 1, ndiv, r1, &r31, &r01, &rc);
    div4(f, d + 1, ndiv, r2, &r02, &r32, &rc);
    div4(f, d + 1, ndiv, r3, &r32, &r31, &rc);
}

static void div_corner(const PsFace *f, DivVertex *d, const RWorldVec *v, const PsVertex *t, r_u16 uv, const uint8_t c[3]) {
    d->vx = v->x;
    d->vy = v->y;
    d->vz = v->z;
    d->u = (uint8_t)(uv & 0xff);
    d->v = (uint8_t)(uv >> 8);
    memcpy(d->c, c, 3);
    d->sx = t->sx;
    d->sy = t->sy;
    d->sz = (uint32_t)(int32_t)t->z; /* div.rN.sz = vN->z: a short into the RVECTOR's word */
    (void)f;
}

/* the material of a face: the CLUT and tpage halfwords, the code's raw and semi bits */
static void ps_material(PsFace *f, r_u32 uv0_clut, r_u32 uv1_tpage, int code) {
    f->clut = (r_u16)(uv0_clut >> 16);
    f->tpage = (r_u16)(uv1_tpage >> 16);
    f->raw = code & 1;
    f->semi = (code & 2) != 0;
    f->abr = (f->tpage >> 5) & 3;
}

/* z_max and the OT key of a face, as the drawers compute them; 0: culled (z_ot >= 4096 or < 4) */
static int ps_ot_key(const PsVertex *const *v, int n, int depth_bias, int *key) {
    int z_max = v[0]->z, k;

    for (k = 1; k < n; k++) {
        if (z_max < v[k]->z) {
            z_max = v[k]->z;
        }
    }
    *key = (z_max >> 5) + depth_bias;
    return !(*key >= 4096 || *key < 4);
}

#define PS_UV(word) ((r_u16)((word) & 0xffff))

static void ps_world(const World *o, const RFrame *frame, RDrawList *out) {
    const RWorldView *w = o->w;
    int n = w->n_blocks, i, total = 0, pass;
    int *first = NULL;
    static int *firsts;
    static int firsts_cap;
    PsFace f;

    /* world_project_parts: every block's vertices */
    if (n > firsts_cap) {
        int *p = realloc(firsts, (size_t)n * sizeof *p);

        if (p == NULL) {
            return;
        }
        firsts = p;
        firsts_cap = n;
    }
    first = firsts;
    for (i = 0; i < n; i++) {
        first[i] = total;
        total += o->meshes[o->blocks[i].mesh].n_vertices;
    }
    if (total > ps_cap) {
        PsVertex *p = realloc(ps_verts, (size_t)total * sizeof *p);

        if (p == NULL) {
            return;
        }
        ps_verts = p;
        ps_cap = total;
    }
    memset(&f, 0, sizeof f);
    f.out = out;
    f.o = o;
    f.x.h = (unsigned)w->h;
    f.x.ofx = w->ofx;
    f.x.ofy = w->ofy;
    f.ofs_x = frame != NULL ? frame->draw_ofs_x : 0;
    f.ofs_y = frame != NULL ? frame->draw_ofs_y : 0;
    for (i = 0; i < n; i++) {
        const RWorldBlock *b = &o->blocks[i];
        const RWorldMesh *m = &o->meshes[b->mesh];
        int nv = m->n_vertices, k, near = w->depth_cue_near, far = w->depth_cue_far;

        f.x.m = (const short(*)[3])w->quarter[b->turn & 3];
        f.x.tr = b->trans;
        for (k = 0; k < nv; k++) {
            const RWorldVec *v = mesh_vertex(o, m, (unsigned)k * 8u);
            PsVertex *t = &ps_verts[first[i] + k];
            int sx, sy, p;
            unsigned sz;

            ps_rtp(&f.x, v->x, v->y, v->z, &sx, &sy, &sz);
            t->sx = (short)sx;
            t->sy = (short)sy;
            t->z = (short)sz;
            p = near != far ? (int)(((int32_t)((uint32_t)(t->z - near) << 12)) / (far - near)) : 0;
            t->p = (short)p;
            /* the RTPS remainder (the last n_vertices % 3) is also capped at 4065 */
            if (k >= nv - nv % 3 && t->p > 4065) {
                t->p = 4065;
            }
            if (t->p < 0) {
                t->p = 0;
            }
        }
    }

    /* the drawers, in world_draw's order: FT3, FT4, GT3, GT4 far, then the same near; each walks
     * the visible list from its end */
    for (pass = 0; pass < 8; pass++) {
        int near_pass = pass >= 4, kind = pass & 3;

        for (i = n - 1; i >= 0; i--) {
            const RWorldBlock *b = &o->blocks[i];
            const RWorldMesh *m = &o->meshes[b->mesh];
            const PsVertex *pv = &ps_verts[first[i]];
            int turn = b->turn & 3, k;

            if (((b->draw_flags & 3) != 0) != near_pass) {
                continue;
            }
            f.b = b;
            f.x.m = (const short(*)[3])w->quarter[turn];
            f.x.tr = b->trans;
#define PV(index) ((const PsVertex *)(const void *)((const unsigned char *)pv + (index)))
#define MV(index) mesh_vertex(o, m, (index))
#define NV(index) mesh_normal(o, m, (index))
            if (kind == 0) {
                const RWorldFT3 *fc = faces_ft3(o, m);

                for (k = 0; k < m->n_ft3; k++, fc++) {
                    const PsVertex *v[3] = { PV(fc->i0), PV(fc->i1), PV(fc->i2) };
                    int x[3], y[3], j, opz = ps_nclip(v[0], v[1], v[2]);
                    uint8_t uv[3][2], c[3][3], lit[3];

                    if (opz <= 0 || !ps_ot_key(v, 3, fc->depth_bias, &f.ot_key)) {
                        continue;
                    }
                    ps_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    for (j = 0; j < 3; j++) {
                        x[j] = v[j]->sx;
                        y[j] = v[j]->sy;
                    }
                    uv[0][0] = (uint8_t)fc->uv0_clut;
                    uv[0][1] = (uint8_t)(fc->uv0_clut >> 8);
                    uv[1][0] = (uint8_t)fc->uv1_tpage;
                    uv[1][1] = (uint8_t)(fc->uv1_tpage >> 8);
                    uv[2][0] = (uint8_t)fc->uv2;
                    uv[2][1] = (uint8_t)(fc->uv2 >> 8);
                    gte_nccs(w, turn, NV(fc->normal), w->rgb, lit);
                    if (!near_pass) {
                        ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                        continue;
                    }
                    for (j = 0; j < 3; j++) {
                        gte_dpcs(w, lit, v[j]->p, c[j]);
                        world_tint(w->mode, c[j]);
                    }
                    if (opz > 16384) {
                        DivVertex d[3];
                        int ndiv = opz > 0x10000 ? 3 : opz > 0x8000 ? 2 : 1;
                        const RWorldVec *mv[3] = { MV(fc->i0), MV(fc->i1), MV(fc->i2) };
                        r_u16 uvs[3] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2 };

                        for (j = 0; j < 3; j++) {
                            div_corner(&f, &d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        div3(&f, 0, ndiv, &d[0], &d[1], &d[2]);
                    } else {
                        ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                    }
                }
            } else if (kind == 1) {
                const RWorldFT4 *fc = faces_ft4(o, m);

                for (k = 0; k < m->n_ft4; k++, fc++) {
                    const PsVertex *v[4] = { PV(fc->i0), PV(fc->i1), PV(fc->i2), PV(fc->i3) };
                    int x[4], y[4], j, opz = ps_nclip(v[0], v[1], v[2]), opz2 = ps_nclip(v[3], v[1], v[2]);
                    uint8_t uv[4][2], c[4][3], lit[3];

                    if ((opz <= 0 && opz2 >= 0) || !ps_ot_key(v, 4, fc->depth_bias, &f.ot_key)) {
                        continue;
                    }
                    ps_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    for (j = 0; j < 4; j++) {
                        x[j] = v[j]->sx;
                        y[j] = v[j]->sy;
                    }
                    uv[0][0] = (uint8_t)fc->uv0_clut;
                    uv[0][1] = (uint8_t)(fc->uv0_clut >> 8);
                    uv[1][0] = (uint8_t)fc->uv1_tpage;
                    uv[1][1] = (uint8_t)(fc->uv1_tpage >> 8);
                    uv[2][0] = (uint8_t)fc->uv2;
                    uv[2][1] = (uint8_t)(fc->uv2 >> 8);
                    uv[3][0] = (uint8_t)fc->uv3;
                    uv[3][1] = (uint8_t)(fc->uv3 >> 8);
                    gte_nccs(w, turn, NV(fc->normal), w->rgb, lit);
                    if (!near_pass) {
                        ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                        continue;
                    }
                    for (j = 0; j < 4; j++) {
                        gte_dpcs(w, lit, v[j]->p, c[j]);
                        world_tint(w->mode, c[j]);
                    }
                    if (opz > 16384 || opz2 < -16384) {
                        DivVertex d[4];
                        int ndiv = (opz > 0x8000 || opz2 < -0x8000) ? 2 : 1; /* (FT4 near stops at 2) */
                        const RWorldVec *mv[4] = { MV(fc->i0), MV(fc->i1), MV(fc->i2), MV(fc->i3) };
                        r_u16 uvs[4] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2, fc->uv3 };

                        for (j = 0; j < 4; j++) {
                            div_corner(&f, &d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        div4(&f, 0, ndiv, &d[0], &d[1], &d[2], &d[3]);
                    } else {
                        ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                    }
                }
            } else if (kind == 2) {
                const RWorldGT3 *fc = faces_gt3(o, m);

                for (k = 0; k < m->n_gt3; k++, fc++) {
                    const PsVertex *v[3] = { PV(fc->i0), PV(fc->i1), PV(fc->i2) };
                    const RWorldVec *nv[3] = { NV(fc->n0), NV(fc->n1), NV(fc->n2) };
                    int x[3], y[3], j, opz = ps_nclip(v[0], v[1], v[2]);
                    uint8_t uv[3][2], c[3][3];

                    if (opz <= 0 || !ps_ot_key(v, 3, fc->depth_bias, &f.ot_key)) {
                        continue;
                    }
                    ps_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    for (j = 0; j < 3; j++) {
                        x[j] = v[j]->sx;
                        y[j] = v[j]->sy;
                        if (near_pass) {
                            gte_ncds(w, turn, nv[j], w->rgb, v[j]->p, c[j]);
                            world_tint(w->mode, c[j]);
                        } else {
                            gte_nccs(w, turn, nv[j], w->rgb, c[j]);
                        }
                    }
                    uv[0][0] = (uint8_t)fc->uv0_clut;
                    uv[0][1] = (uint8_t)(fc->uv0_clut >> 8);
                    uv[1][0] = (uint8_t)fc->uv1_tpage;
                    uv[1][1] = (uint8_t)(fc->uv1_tpage >> 8);
                    uv[2][0] = (uint8_t)fc->uv2;
                    uv[2][1] = (uint8_t)(fc->uv2 >> 8);
                    if (near_pass && opz > 16384) {
                        DivVertex d[3];
                        int ndiv = opz > 0x10000 ? 3 : opz > 0x8000 ? 2 : 1;
                        const RWorldVec *mv[3] = { MV(fc->i0), MV(fc->i1), MV(fc->i2) };
                        r_u16 uvs[3] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2 };

                        for (j = 0; j < 3; j++) {
                            div_corner(&f, &d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        div3(&f, 0, ndiv, &d[0], &d[1], &d[2]);
                    } else {
                        ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                    }
                }
            } else {
                const RWorldGT4 *fc = faces_gt4(o, m);

                for (k = 0; k < m->n_gt4; k++, fc++) {
                    const PsVertex *v[4] = { PV(fc->i0), PV(fc->i1), PV(fc->i2), PV(fc->i3) };
                    const RWorldVec *nv[4] = { NV(fc->n0), NV(fc->n1), NV(fc->n2), NV(fc->n3) };
                    int x[4], y[4], j, opz = ps_nclip(v[0], v[1], v[2]), opz2 = ps_nclip(v[3], v[1], v[2]);
                    uint8_t uv[4][2], c[4][3];

                    if ((opz <= 0 && opz2 >= 0) || !ps_ot_key(v, 4, fc->depth_bias, &f.ot_key)) {
                        continue;
                    }
                    ps_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    for (j = 0; j < 4; j++) {
                        x[j] = v[j]->sx;
                        y[j] = v[j]->sy;
                        if (near_pass) {
                            gte_ncds(w, turn, nv[j], w->rgb, v[j]->p, c[j]);
                            world_tint(w->mode, c[j]);
                        } else {
                            gte_nccs(w, turn, nv[j], w->rgb, c[j]);
                        }
                    }
                    uv[0][0] = (uint8_t)fc->uv0_clut;
                    uv[0][1] = (uint8_t)(fc->uv0_clut >> 8);
                    uv[1][0] = (uint8_t)fc->uv1_tpage;
                    uv[1][1] = (uint8_t)(fc->uv1_tpage >> 8);
                    uv[2][0] = (uint8_t)fc->uv2;
                    uv[2][1] = (uint8_t)(fc->uv2 >> 8);
                    uv[3][0] = (uint8_t)fc->uv3;
                    uv[3][1] = (uint8_t)(fc->uv3 >> 8);
                    if (near_pass && (opz > 16384 || opz2 < -16384)) {
                        DivVertex d[4];
                        int ndiv = (opz > 0x10000 || opz2 < -0x10000) ? 3 : (opz > 0x8000 || opz2 < -0x8000) ? 2 : 1;
                        const RWorldVec *mv[4] = { MV(fc->i0), MV(fc->i1), MV(fc->i2), MV(fc->i3) };
                        r_u16 uvs[4] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2, fc->uv3 };

                        for (j = 0; j < 4; j++) {
                            div_corner(&f, &d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        div4(&f, 0, ndiv, &d[0], &d[1], &d[2], &d[3]);
                    } else {
                        ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                    }
                }
            }
#undef PV
#undef MV
#undef NV
        }
    }
}

/* ---- modern: camera space, perspective, depth, fog per pixel -------------------------------------- */

typedef struct {
    float x, y, z;
} MVertex;

static MVertex *m_verts;
static int m_cap;

typedef struct {
    RDrawList *out;
    int ot_key;
    r_u16 tpage, clut;
    int semi, raw, abr;
} MFace;

/* the camera sees the front of a triangle: the PS1's NCLIP sign (> 0), from camera space (the sign of
 * det[v0 v1 v2], which NCLIP is H^2 / (z0 z1 z2) times; correct across the eye plane too) */
static double m_det(const MVertex *a, const MVertex *b, const MVertex *c) {
    return (double)a->x * ((double)b->y * c->z - (double)b->z * c->y) -
           (double)a->y * ((double)b->x * c->z - (double)b->z * c->x) +
           (double)a->z * ((double)b->x * c->y - (double)b->y * c->x);
}

static int m_ot_key(const MVertex *const *v, int n, int depth_bias) {
    float z = v[0]->z;
    int k;

    for (k = 1; k < n; k++) {
        z = v[k]->z > z ? v[k]->z : z;
    }
    return ((int)floorf(z) >> 5) + depth_bias;
}

static void m_emit(const MFace *f, int n, const MVertex *const *v, const uint8_t (*uv)[2], const uint8_t (*c)[3], int gouraud) {
    RPrim *p = render_list_add(f->out, R_PATH_WORLD);
    int k;

    if (p == NULL) {
        return;
    }
    p->flags = R_PRIM_TEXTURED | R_PRIM_FOG | (n == 4 ? R_PRIM_QUAD : 0) | (gouraud ? R_PRIM_GOURAUD : 0) |
               (f->raw ? R_PRIM_RAW : 0) | (f->semi ? R_PRIM_SEMI : 0);
    p->space = R_SPACE_VIEW;
    p->layer = R_LAYER_SCENE;
    p->abr = (r_u8)f->abr;
    p->tpage = f->tpage;
    p->clut = f->clut;
    p->ot_key = f->ot_key;
    for (k = 0; k < n; k++) {
        RVertex *o = &p->v[k];

        o->x = v[k]->x;
        o->y = v[k]->y;
        o->z = v[k]->z;
        o->u = (float)uv[k][0];
        o->v = (float)uv[k][1];
        o->r = c[gouraud ? k : 0][0];
        o->g = c[gouraud ? k : 0][1];
        o->b = c[gouraud ? k : 0][2];
        o->a = 0;
    }
}

static void m_material(MFace *f, r_u32 uv0_clut, r_u32 uv1_tpage, int code) {
    f->clut = (r_u16)(uv0_clut >> 16);
    f->tpage = (r_u16)(uv1_tpage >> 16);
    f->raw = code & 1;
    f->semi = (code & 2) != 0;
    f->abr = (f->tpage >> 5) & 3;
}

static void m_uv(uint8_t uv[2], r_u16 word) {
    uv[0] = (uint8_t)(word & 0xff);
    uv[1] = (uint8_t)(word >> 8);
}

static void modern_world(const World *o, RDrawList *out) {
    const RWorldView *w = o->w;
    int n = w->n_blocks, i, total = 0, pass;
    static int *firsts;
    static int firsts_cap;
    double view[3][3];
    MFace f;

    if (n > firsts_cap) {
        int *p = realloc(firsts, (size_t)n * sizeof *p);

        if (p == NULL) {
            return;
        }
        firsts = p;
        firsts_cap = n;
    }
    for (i = 0; i < n; i++) {
        firsts[i] = total;
        total += o->meshes[o->blocks[i].mesh].n_vertices;
    }
    if (total > m_cap) {
        MVertex *p = realloc(m_verts, (size_t)total * sizeof *p);

        if (p == NULL) {
            return;
        }
        m_verts = p;
        m_cap = total;
    }
    for (i = 0; i < 9; i++) {
        view[i / 3][i % 3] = w->view_m[i / 3][i % 3] / 4096.0;
    }
    /* camera space: the block's quarter turn of the view on its vertices, plus the view on the
     * block's offset from the eye, in double (retail halves the offset to 16 bits and rounds) */
    for (i = 0; i < n; i++) {
        const RWorldBlock *b = &o->blocks[i];
        const RWorldMesh *m = &o->meshes[b->mesh];
        const short (*q)[3] = (const short(*)[3])w->quarter[b->turn & 3];
        double d[3], t[3];
        int k, r;

        for (k = 0; k < 3; k++) {
            d[k] = (double)b->cell[k] - (double)w->eye[k];
        }
        for (r = 0; r < 3; r++) {
            t[r] = w->view_t[r] + view[r][0] * d[0] + view[r][1] * d[1] + view[r][2] * d[2];
        }
        for (k = 0; k < m->n_vertices; k++) {
            const RWorldVec *v = mesh_vertex(o, m, (unsigned)k * 8u);
            MVertex *c = &m_verts[firsts[i] + k];

            c->x = (float)(t[0] + (q[0][0] * (double)v->x + q[0][1] * (double)v->y + q[0][2] * (double)v->z) / 4096.0);
            c->y = (float)(t[1] + (q[1][0] * (double)v->x + q[1][1] * (double)v->y + q[1][2] * (double)v->z) / 4096.0);
            c->z = (float)(t[2] + (q[2][0] * (double)v->x + q[2][1] * (double)v->y + q[2][2] * (double)v->z) / 4096.0);
        }
    }
    memset(&f, 0, sizeof f);
    f.out = out;
    /* every face once, lit, in the drawers' order (only semi-transparent faces care) */
    for (pass = 0; pass < 4; pass++) {
        for (i = n - 1; i >= 0; i--) {
            const RWorldBlock *b = &o->blocks[i];
            const RWorldMesh *m = &o->meshes[b->mesh];
            const MVertex *mv = &m_verts[firsts[i]];
            int turn = b->turn & 3, k, j;

#define MVV(index) (&mv[(index) / 8u])
#define NV(index) mesh_normal(o, m, (index))
            if (pass == 0) {
                const RWorldFT3 *fc = faces_ft3(o, m);

                for (k = 0; k < m->n_ft3; k++, fc++) {
                    const MVertex *v[3] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2) };
                    uint8_t uv[3][2], lit[1][3];

                    if (!(m_det(v[0], v[1], v[2]) > 0.0)) {
                        continue;
                    }
                    m_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    f.ot_key = m_ot_key(v, 3, fc->depth_bias);
                    m_uv(uv[0], PS_UV(fc->uv0_clut));
                    m_uv(uv[1], PS_UV(fc->uv1_tpage));
                    m_uv(uv[2], fc->uv2);
                    gte_nccs(w, turn, NV(fc->normal), w->rgb, lit[0]);
                    m_emit(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                }
            } else if (pass == 1) {
                const RWorldFT4 *fc = faces_ft4(o, m);

                for (k = 0; k < m->n_ft4; k++, fc++) {
                    const MVertex *v[4] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2), MVV(fc->i3) };
                    uint8_t uv[4][2], lit[1][3];

                    if (!(m_det(v[0], v[1], v[2]) > 0.0) && !(m_det(v[3], v[1], v[2]) < 0.0)) {
                        continue;
                    }
                    m_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    f.ot_key = m_ot_key(v, 4, fc->depth_bias);
                    m_uv(uv[0], PS_UV(fc->uv0_clut));
                    m_uv(uv[1], PS_UV(fc->uv1_tpage));
                    m_uv(uv[2], fc->uv2);
                    m_uv(uv[3], fc->uv3);
                    gte_nccs(w, turn, NV(fc->normal), w->rgb, lit[0]);
                    m_emit(&f, 4, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                }
            } else if (pass == 2) {
                const RWorldGT3 *fc = faces_gt3(o, m);

                for (k = 0; k < m->n_gt3; k++, fc++) {
                    const MVertex *v[3] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2) };
                    const RWorldVec *nv[3] = { NV(fc->n0), NV(fc->n1), NV(fc->n2) };
                    uint8_t uv[3][2], c[3][3];

                    if (!(m_det(v[0], v[1], v[2]) > 0.0)) {
                        continue;
                    }
                    m_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    f.ot_key = m_ot_key(v, 3, fc->depth_bias);
                    m_uv(uv[0], PS_UV(fc->uv0_clut));
                    m_uv(uv[1], PS_UV(fc->uv1_tpage));
                    m_uv(uv[2], fc->uv2);
                    for (j = 0; j < 3; j++) {
                        gte_nccs(w, turn, nv[j], w->rgb, c[j]);
                    }
                    m_emit(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                }
            } else {
                const RWorldGT4 *fc = faces_gt4(o, m);

                for (k = 0; k < m->n_gt4; k++, fc++) {
                    const MVertex *v[4] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2), MVV(fc->i3) };
                    const RWorldVec *nv[4] = { NV(fc->n0), NV(fc->n1), NV(fc->n2), NV(fc->n3) };
                    uint8_t uv[4][2], c[4][3];

                    if (!(m_det(v[0], v[1], v[2]) > 0.0) && !(m_det(v[3], v[1], v[2]) < 0.0)) {
                        continue;
                    }
                    m_material(&f, fc->uv0_clut, fc->uv1_tpage, fc->code);
                    f.ot_key = m_ot_key(v, 4, fc->depth_bias);
                    m_uv(uv[0], PS_UV(fc->uv0_clut));
                    m_uv(uv[1], PS_UV(fc->uv1_tpage));
                    m_uv(uv[2], fc->uv2);
                    m_uv(uv[3], fc->uv3);
                    for (j = 0; j < 4; j++) {
                        gte_nccs(w, turn, nv[j], w->rgb, c[j]);
                    }
                    m_emit(&f, 4, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
                }
            }
#undef MVV
#undef NV
        }
    }
}

void render_world_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out) {
    World o;

    (void)prev; /* M2h: the camera (eye, rot, view_m) interpolates; the blocks are static */
    if (!world_open(chunk, &o)) {
        return;
    }
    if (ctx->settings->ps1_look) {
        ps_world(&o, ctx->cur, out);
    } else {
        modern_world(&o, out);
    }
}
