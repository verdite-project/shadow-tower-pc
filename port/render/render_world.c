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
#include "render_mesh.h"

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

/* the GTE's lighting per quarter turn (the light matrix turns with the block) */
static void world_lights(const RWorldView *w, RGteLight lights[4]) {
    int t;

    for (t = 0; t < 4; t++) {
        memcpy(lights[t].llm, w->llm[t], sizeof lights[t].llm);
        memcpy(lights[t].lcm, w->lcm, sizeof lights[t].lcm);
        memcpy(lights[t].bk, w->bk, sizeof lights[t].bk);
        memcpy(lights[t].fc, w->fc, sizeof lights[t].fc);
    }
}

/* ---- the PS1 look: the retail drawers replayed ---------------------------------------------------- */

static PsVertex *ps_verts;
static int ps_cap;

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

static void ps_world(const World *o, const RFrame *frame, RDrawList *out) {
    const RWorldView *w = o->w;
    int n = w->n_blocks, i, total = 0, pass;
    int *first = NULL;
    static int *firsts;
    static int firsts_cap;
    PsFace f;
    RGteLight lights[4];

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
    world_lights(w, lights);
    f.out = out;
    f.path = R_PATH_WORLD;
    f.layer = R_LAYER_SCENE;
    f.gouraud = 1;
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
                    rg_nccs(&lights[turn], NV(fc->normal), w->rgb, lit);
                    if (!near_pass) {
                        ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                        continue;
                    }
                    for (j = 0; j < 3; j++) {
                        rg_dpcs(&lights[0], lit, v[j]->p, c[j]);
                        rg_tint(w->mode, c[j]);
                    }
                    if (opz > 16384) {
                        DivVertex d[3];
                        int ndiv = opz > 0x10000 ? 3 : opz > 0x8000 ? 2 : 1;
                        const RWorldVec *mv[3] = { MV(fc->i0), MV(fc->i1), MV(fc->i2) };
                        r_u16 uvs[3] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2 };

                        for (j = 0; j < 3; j++) {
                            ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        ps_div3(&f, ndiv, &d[0], &d[1], &d[2]);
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
                    rg_nccs(&lights[turn], NV(fc->normal), w->rgb, lit);
                    if (!near_pass) {
                        ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])lit, 0);
                        continue;
                    }
                    for (j = 0; j < 4; j++) {
                        rg_dpcs(&lights[0], lit, v[j]->p, c[j]);
                        rg_tint(w->mode, c[j]);
                    }
                    if (opz > 16384 || opz2 < -16384) {
                        DivVertex d[4];
                        int ndiv = (opz > 0x8000 || opz2 < -0x8000) ? 2 : 1; /* (FT4 near stops at 2) */
                        const RWorldVec *mv[4] = { MV(fc->i0), MV(fc->i1), MV(fc->i2), MV(fc->i3) };
                        r_u16 uvs[4] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2, fc->uv3 };

                        for (j = 0; j < 4; j++) {
                            ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        ps_div4(&f, ndiv, &d[0], &d[1], &d[2], &d[3]);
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
                            rg_ncds(&lights[turn], nv[j], w->rgb, v[j]->p, c[j]);
                            rg_tint(w->mode, c[j]);
                        } else {
                            rg_nccs(&lights[turn], nv[j], w->rgb, c[j]);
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
                            ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        ps_div3(&f, ndiv, &d[0], &d[1], &d[2]);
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
                            rg_ncds(&lights[turn], nv[j], w->rgb, v[j]->p, c[j]);
                            rg_tint(w->mode, c[j]);
                        } else {
                            rg_nccs(&lights[turn], nv[j], w->rgb, c[j]);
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
                            ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                        }
                        ps_div4(&f, ndiv, &d[0], &d[1], &d[2], &d[3]);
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

static MVertex *m_verts;
static int m_cap;

static int m_ot_key(const MVertex *const *v, int n, int depth_bias) {
    float z = v[0]->z;
    int k;

    for (k = 1; k < n; k++) {
        z = v[k]->z > z ? v[k]->z : z;
    }
    return ((int)floorf(z) >> 5) + depth_bias;
}

/* the blocks modern draws: retail's, and with the extended draw distance (draw_distance > 1) the
 * potentially visible ones it did not draw that lie within the extended range: retail's measure
 * (vis_cull_by_range: squared 2048-unit steps from the eye to the block's corner, against
 * (depth_cue_far / 2048 + 2) squared) with the depth cue's far distance scaled */
static int *sel;
static int sel_cap;

/* M2g: whether a block lies at least partly inside the native view: the PS1's 4:3 screen widened to
 * `wide` (Hor+, around the screen's centre) and the near plane. A sphere around the block's mesh, in camera
 * space, against the frustum's planes (conservative: only blocks wholly outside one plane are dropped). */
static int block_in_view(const World *o, const RWorldBlock *b, float wide) {
    const RWorldView *w = o->w;
    const RWorldMesh *m = &o->meshes[b->mesh];
    const short (*q)[3] = (const short(*)[3])w->quarter[b->turn & 3];
    double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 }, c[3], d[3], t[3], r = 0.0;
    double h = w->h > 0 ? (double)w->h : 300.0, ox = (double)w->ofx / 65536.0, oy = (double)w->ofy / 65536.0;
    double sx[2], sy[2];
    int k, a;

    if (m->n_vertices == 0) {
        return 0;
    }
    for (k = 0; k < m->n_vertices; k++) {
        const RWorldVec *v = mesh_vertex(o, m, (unsigned)k * 8u);
        double p[3] = { v->x, v->y, v->z };

        for (a = 0; a < 3; a++) {
            lo[a] = p[a] < lo[a] ? p[a] : lo[a];
            hi[a] = p[a] > hi[a] ? p[a] : hi[a];
        }
    }
    for (a = 0; a < 3; a++) {
        c[a] = (lo[a] + hi[a]) * 0.5;
        r += (hi[a] - lo[a]) * (hi[a] - lo[a]) * 0.25;
        d[a] = (double)b->cell[a] - (double)w->eye[a];
    }
    r = sqrt(r) + 64.0;
    for (a = 0; a < 3; a++) {
        t[a] = (double)w->view_t[a] +
               ((double)w->view_m[a][0] * d[0] + (double)w->view_m[a][1] * d[1] + (double)w->view_m[a][2] * d[2] +
                   (double)q[a][0] * c[0] + (double)q[a][1] * c[1] + (double)q[a][2] * c[2]) / 4096.0;
    }
    if (t[2] + r < 16.0) {
        return 0; /* behind the near plane */
    }
    /* the screen's edges as slopes x/z, y/z: x in 160 -+ 160 * wide (the picture's centre stays at 160) */
    sx[0] = (160.0 - 160.0 * wide - ox) / h;
    sx[1] = (160.0 + 160.0 * wide - ox) / h;
    sy[0] = (0.0 - oy) / h;
    sy[1] = (240.0 - oy) / h;
    /* a plane x = s z, its inside x >= s z (left) or x <= s z (right): the signed distance against r */
    if ((t[0] - sx[0] * t[2]) / sqrt(1.0 + sx[0] * sx[0]) < -r || (sx[1] * t[2] - t[0]) / sqrt(1.0 + sx[1] * sx[1]) < -r ||
            (t[1] - sy[0] * t[2]) / sqrt(1.0 + sy[0] * sy[0]) < -r || (sy[1] * t[2] - t[1]) / sqrt(1.0 + sy[1] * sy[1]) < -r) {
        return 0;
    }
    return 1;
}

static int select_blocks(const World *o, float draw_distance, float wide) {
    const RWorldView *w = o->w;
    int more = draw_distance > 1.0f || wide > 1.0001f;
    int n = w->n_blocks, total = w->n_blocks + (more ? w->n_extra : 0), i;
    long r, range;

    if (total > sel_cap) {
        int *p = realloc(sel, (size_t)total * sizeof *p);

        if (p == NULL) {
            return 0;
        }
        sel = p;
        sel_cap = total;
    }
    for (i = 0; i < w->n_blocks; i++) {
        sel[i] = i;
    }
    if (total == w->n_blocks) {
        return n;
    }
    r = (long)((double)w->depth_cue_far * draw_distance) / 2048 + 2;
    range = r * r;
    for (i = w->n_blocks; i < total; i++) {
        const RWorldBlock *b = &o->blocks[i];
        long dx = (b->cell[0] - w->eye[0]) / 2048, dy = (b->cell[1] - w->eye[1]) / 2048, dz = (b->cell[2] - w->eye[2]) / 2048;

        /* M2g: within the range, and inside the native view (the widescreen picture sees past retail's wedge) */
        if (dx * dx + dy * dy + dz * dz <= range && block_in_view(o, b, wide > 1.0f ? wide : 1.0f)) {
            sel[n++] = i;
        }
    }
    return n;
}

static void modern_world(const World *o, RDrawList *out, float draw_distance, float wide) {
    const RWorldView *w = o->w;
    int n = select_blocks(o, draw_distance, wide), i, total = 0, pass;
    static int *firsts;
    static int firsts_cap;
    double view[3][3];
    MFace f;
    RGteLight lights[4];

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
        total += o->meshes[o->blocks[sel[i]].mesh].n_vertices;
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
        const RWorldBlock *b = &o->blocks[sel[i]];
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
    world_lights(w, lights);
    f.out = out;
    f.path = R_PATH_WORLD;
    f.layer = R_LAYER_SCENE;
    f.fog = 1;
    /* every face once, lit, in the drawers' order (only semi-transparent faces care) */
    for (pass = 0; pass < 4; pass++) {
        for (i = n - 1; i >= 0; i--) {
            const RWorldBlock *b = &o->blocks[sel[i]];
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
                    rg_nccs(&lights[turn], NV(fc->normal), w->rgb, lit[0]);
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
                    rg_nccs(&lights[turn], NV(fc->normal), w->rgb, lit[0]);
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
                        rg_nccs(&lights[turn], nv[j], w->rgb, c[j]);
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
                        rg_nccs(&lights[turn], nv[j], w->rgb, c[j]);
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
        modern_world(&o, out, ctx->settings->draw_distance, ctx->wide);
    }
}
