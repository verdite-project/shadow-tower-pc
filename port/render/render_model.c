/*
 * The native models (M2d): the R_EMIT_MODEL emitter (port/include/port/render_model.h; recorded
 * by game/render/st_render_model.c). docs/M2_MODELS.md is the guide. Host code.
 *
 * One chunk is one model part as a part drawer had it. Two ways to draw it:
 *
 * - Modern (default): the part's faces once, in camera space (R_SPACE_VIEW) from the model-space
 *   vertices and the GTE's rotation and translation, in double: the GPU projects them with
 *   perspective-correct texturing, a depth buffer and near-plane clipping. No subdivision, no
 *   near/far OT cut, back faces culled in 3D (a quad is kept if either half faces the camera). The
 *   light is retail's (the GTE's integer NCCS/NCCT per face or corner); the depth cue and the tints
 *   are applied per pixel (R_PRIM_FOG) to every part, as for the world, so a model no longer
 *   switches between the fogged and unfogged drawers with its distance. Shadows and decals (flat
 *   object and item parts: writing, markings laid on a wall or floor) are pulled a few units toward
 *   the eye (along the view ray: the picture does not move) so they do not fight the surface they
 *   lie on (part_is_decal), and so are single faces lying in a world face (face_on_surface: a closed
 *   door in its doorway); a decal the game lifts by an OT bias out of the wall it is set into comes out
 *   in front of that wall (decal_embed_depth). The hands are their own layer (depth cleared first).
 *
 * - PS1 look (--ps1-look, and the comparison with the oracle): a replay of the part drawers in
 *   integer arithmetic on the vertices as the face loops read them (screen x/y, z, p): NCLIP, the
 *   OT key and its near/far cut, NCDS/NCDT/NCCS/NCCT with each drawer's depth-cue value and tints,
 *   the RCpoly subdivision of large faces (mesh_div, with clut_base), and the GPU's 11-bit wrap and
 *   oversize-triangle drop. Screen-space primitives in the drawers' order with their OT keys.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <port/render_model.h>
#include "render_mesh.h"

/* Effects and placements (R_PATH_EFFECT) go through the same part drawers: drawn as models (M2e
 * verified them against the oracle, docs/M2_2D.md; 0 skips them, for comparing models alone). */
#ifndef ST_RENDER_EFFECT_MODELS
#define ST_RENDER_EFFECT_MODELS 1
#endif

typedef struct {
    const RModelPart *m;
    const unsigned char *base;
    RGteLight light;
    int kind;              /* R_KIND_* of the chunk's identity */
} Part;

static int part_open(const RChunk *chunk, Part *o) {
    const RModelPart *m = render_chunk_payload(chunk);
    int i;

    if (chunk->size < sizeof *m || m->size > chunk->size) {
        return 0;
    }
    o->m = m;
    o->kind = R_ID_KIND(chunk->id);
    o->base = (const unsigned char *)m;
    memcpy(o->light.llm, m->llm, sizeof o->light.llm);
    memcpy(o->light.lcm, m->lcm, sizeof o->light.lcm);
    for (i = 0; i < 3; i++) {
        o->light.bk[i] = m->bk[i];
        o->light.fc[i] = m->fc[i];
    }
    return 1;
}

/* vertex and normal indices are byte offsets (8 bytes each); out-of-range ones read zero */
static const RWorldVec zero_vec = { 0, 0, 0, 0 };
static const PsVertex zero_screen = { 0, 0, 0, 0 };

static const RWorldVec *part_vertex(const Part *o, unsigned offset) {
    if (offset + 8u > (unsigned)o->m->n_vertices * 8u) {
        return &zero_vec;
    }
    return (const RWorldVec *)(const void *)(o->base + o->m->vertices + offset);
}

static const PsVertex *part_screen(const Part *o, unsigned offset) {
    if (offset + 8u > (unsigned)o->m->n_vertices * 8u) {
        return &zero_screen;
    }
    return (const PsVertex *)(const void *)(o->base + o->m->screen + offset);
}

static const RWorldVec *part_normal(const Part *o, unsigned offset) {
    if (offset + 8u > (unsigned)o->m->n_normals * 8u) {
        return &zero_vec;
    }
    return (const RWorldVec *)(const void *)(o->base + o->m->normals + offset);
}

static const RWorldFT3 *faces_ft3(const Part *o) {
    return (const RWorldFT3 *)(const void *)(o->base + o->m->faces);
}
static const RWorldFT4 *faces_ft4(const Part *o) {
    return (const RWorldFT4 *)(const void *)(faces_ft3(o) + o->m->n_ft3);
}
static const RWorldGT3 *faces_gt3(const Part *o) {
    return (const RWorldGT3 *)(const void *)(faces_ft4(o) + o->m->n_ft4);
}
static const RWorldGT4 *faces_gt4(const Part *o) {
    return (const RWorldGT4 *)(const void *)(faces_gt3(o) + o->m->n_gt3);
}

/* the drawer's code and tpage bits from its flags (mesh_draw_part: mode = (flags >> 1) & 2 | (flags & 3) << 21) */
static int part_semi(const RModelPart *m) {
    return (m->flags & 4) ? 2 : 0;
}
static r_u32 part_abr(const RModelPart *m) {
    return (r_u32)(m->flags & 3) << 21;
}
/* depth-cued and tinted: mesh_draw_part, and mesh_div_draw_part unless MESH_NO_DEPTH_CUE */
static int part_cued(const RModelPart *m) {
    return m->drawer == R_MODEL_NCDS || (m->drawer == R_MODEL_DIV && !(m->mode & 0x10));
}

static void lit(const Part *o, const RWorldVec *n, int cued, int ir0, uint8_t out[3]) {
    if (cued) {
        rg_ncds(&o->light, n, o->m->rgb, ir0, out);
        rg_tint(o->m->mode, out);
    } else {
        rg_nccs(&o->light, n, o->m->rgb, out);
    }
}

static void uv_words(uint8_t uv[4][2], r_u32 uv0_clut, r_u32 uv1_tpage, r_u16 uv2, r_u16 uv3) {
    uv[0][0] = (uint8_t)uv0_clut;
    uv[0][1] = (uint8_t)(uv0_clut >> 8);
    uv[1][0] = (uint8_t)uv1_tpage;
    uv[1][1] = (uint8_t)(uv1_tpage >> 8);
    uv[2][0] = (uint8_t)uv2;
    uv[2][1] = (uint8_t)(uv2 >> 8);
    uv[3][0] = (uint8_t)uv3;
    uv[3][1] = (uint8_t)(uv3 >> 8);
}

/* the face's OT depth as the drawers compute it (a short); 0: cut (not near_z < z < far_z) */
static int keep_z(const RModelPart *m, int z, int *key) {
    short s = (short)z;

    *key = m->ot_base + s;
    return s < m->far_z && s > m->near_z;
}

static int ndiv3(int opz) {
    return opz > 0x10000 ? 3 : opz > 0x8000 ? 2 : 1;
}
static int ndiv4(int opz, int opz2) {
    return (opz > 0x10000 || opz2 < -0x10000) ? 3 : (opz > 0x8000 || opz2 < -0x8000) ? 2 : 1;
}

/* ---- the PS1 look: the part drawers replayed ------------------------------------------------------ */

static void ps_part(const Part *o, const RFrame *frame, RDrawList *out) {
    const RModelPart *m = o->m;
    int div = m->drawer == R_MODEL_DIV, cued = part_cued(m), semi = part_semi(m), k, j;
    r_u32 abr = part_abr(m);
    PsFace f;

    memset(&f, 0, sizeof f);
    f.out = out;
    f.path = m->path;
    f.layer = m->layer;
    f.x.m = (const short(*)[3])m->rt;
    f.x.tr = m->tr;
    f.x.h = (unsigned)m->h;
    f.x.ofx = m->ofx;
    f.x.ofy = m->ofy;
    f.ofs_x = frame != NULL ? frame->draw_ofs_x : 0;
    f.ofs_y = frame != NULL ? frame->draw_ofs_y : 0;

#define SV(index) part_screen(o, (index))
#define MV(index) part_vertex(o, (index))
#define NV(index) part_normal(o, (index))
    {
        const RWorldFT3 *fc = faces_ft3(o);

        for (k = 0; k < m->n_ft3; k++, fc++) {
            const PsVertex *v[3] = { SV(fc->i0), SV(fc->i1), SV(fc->i2) };
            int x[3], y[3], opz = ps_nclip(v[0], v[1], v[2]);
            uint8_t uv[4][2], c[1][3];

            if (opz <= 0 || !keep_z(m, ((v[0]->z + v[1]->z + v[2]->z) >> 5) / 3 + fc->depth_bias, &f.ot_key)) {
                continue;
            }
            ps_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, 0);
            lit(o, NV(fc->normal), cued, (v[0]->p + v[1]->p + v[2]->p) / 3, c[0]);
            if (div && opz > 16384) {
                DivVertex d[3];
                const r_u16 uvs[3] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2 };
                const RWorldVec *mv[3] = { MV(fc->i0), MV(fc->i1), MV(fc->i2) };

                f.clut = (r_u16)((fc->uv0_clut >> 16) + m->clut_base);
                f.gouraud = 0;
                for (j = 0; j < 3; j++) {
                    ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[0]);
                }
                ps_div3(&f, ndiv3(opz), &d[0], &d[1], &d[2]);
                continue;
            }
            for (j = 0; j < 3; j++) {
                x[j] = v[j]->sx;
                y[j] = v[j]->sy;
            }
            ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
        }
    }
    {
        const RWorldFT4 *fc = faces_ft4(o);

        for (k = 0; k < m->n_ft4; k++, fc++) {
            const PsVertex *v[4] = { SV(fc->i0), SV(fc->i1), SV(fc->i2), SV(fc->i3) };
            int x[4], y[4], opz = ps_nclip(v[0], v[1], v[2]), opz2 = ps_nclip(v[3], v[1], v[2]);
            uint8_t uv[4][2], c[1][3];

            if (div ? (opz <= 0 && opz2 >= 0) : opz <= 0) {
                continue;
            }
            if (!keep_z(m, ((v[0]->z + v[1]->z + v[2]->z + v[3]->z) >> 7) + fc->depth_bias, &f.ot_key)) {
                continue;
            }
            ps_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, fc->uv3);
            lit(o, NV(fc->normal), cued, (v[0]->p + v[1]->p + v[2]->p + v[3]->p) >> 2, c[0]);
            if (div && (opz > 16384 || opz2 < -16384)) {
                DivVertex d[4];
                const r_u16 uvs[4] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2, fc->uv3 };
                const RWorldVec *mv[4] = { MV(fc->i0), MV(fc->i1), MV(fc->i2), MV(fc->i3) };

                f.clut = (r_u16)((fc->uv0_clut >> 16) + m->clut_base);
                f.gouraud = 0;
                for (j = 0; j < 4; j++) {
                    ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[0]);
                }
                ps_div4(&f, ndiv4(opz, opz2), &d[0], &d[1], &d[2], &d[3]);
                continue;
            }
            for (j = 0; j < 4; j++) {
                x[j] = v[j]->sx;
                y[j] = v[j]->sy;
            }
            ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
        }
    }
    {
        const RWorldGT3 *fc = faces_gt3(o);

        for (k = 0; k < m->n_gt3; k++, fc++) {
            const PsVertex *v[3] = { SV(fc->i0), SV(fc->i1), SV(fc->i2) };
            const RWorldVec *nv[3] = { NV(fc->n0), NV(fc->n1), NV(fc->n2) };
            int x[3], y[3], opz = ps_nclip(v[0], v[1], v[2]), ir0;
            uint8_t uv[4][2], c[3][3];

            if (opz <= 0 || !keep_z(m, ((v[0]->z + v[1]->z + v[2]->z) >> 5) / 3 + fc->depth_bias, &f.ot_key)) {
                continue;
            }
            ps_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, 0);
            /* mesh_draw_gt3 weighs corner 0 twice; mesh_div_draw_gt3 takes the mean */
            ir0 = div ? (v[0]->p + v[1]->p + v[2]->p) / 3 : (v[0]->p * 2 + v[1]->p + v[2]->p) >> 2;
            for (j = 0; j < 3; j++) {
                lit(o, nv[j], cued, ir0, c[j]);
            }
            if (div && opz > 16384) {
                DivVertex d[3];
                const r_u16 uvs[3] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2 };
                const RWorldVec *mv[3] = { MV(fc->i0), MV(fc->i1), MV(fc->i2) };

                f.clut = (r_u16)((fc->uv0_clut >> 16) + m->clut_base);
                f.gouraud = 1;
                for (j = 0; j < 3; j++) {
                    ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                }
                ps_div3(&f, ndiv3(opz), &d[0], &d[1], &d[2]);
                continue;
            }
            for (j = 0; j < 3; j++) {
                x[j] = v[j]->sx;
                y[j] = v[j]->sy;
            }
            ps_emit(&f, 3, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
        }
    }
    {
        const RWorldGT4 *fc = faces_gt4(o);

        for (k = 0; k < m->n_gt4; k++, fc++) {
            const PsVertex *v[4] = { SV(fc->i0), SV(fc->i1), SV(fc->i2), SV(fc->i3) };
            const RWorldVec *nv[4] = { NV(fc->n0), NV(fc->n1), NV(fc->n2), NV(fc->n3) };
            int x[4], y[4], opz = ps_nclip(v[0], v[1], v[2]), opz2 = ps_nclip(v[3], v[1], v[2]), ir0;
            uint8_t uv[4][2], c[4][3];

            if (div ? (opz <= 0 && opz2 >= 0) : opz <= 0) {
                continue;
            }
            if (!keep_z(m, ((v[0]->z + v[1]->z + v[2]->z + v[3]->z) >> 7) + fc->depth_bias, &f.ot_key)) {
                continue;
            }
            ps_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, fc->uv3);
            ir0 = (v[0]->p + v[1]->p + v[2]->p + v[3]->p) >> 2;
            for (j = 0; j < 3; j++) {
                lit(o, nv[j], cued, ir0, c[j]);
            }
            /* corner 3: mesh_draw_gt4 cues it by corner 0's p, mesh_div_draw_gt4 keeps the mean */
            lit(o, nv[3], cued, div ? ir0 : v[0]->p, c[3]);
            if (div && (opz > 16384 || opz2 < -16384)) {
                DivVertex d[4];
                const r_u16 uvs[4] = { PS_UV(fc->uv0_clut), PS_UV(fc->uv1_tpage), fc->uv2, fc->uv3 };
                const RWorldVec *mv[4] = { MV(fc->i0), MV(fc->i1), MV(fc->i2), MV(fc->i3) };

                f.clut = (r_u16)((fc->uv0_clut >> 16) + m->clut_base);
                f.gouraud = 1;
                for (j = 0; j < 4; j++) {
                    ps_div_corner(&d[j], mv[j], v[j], uvs[j], c[j]);
                }
                ps_div4(&f, ndiv4(opz, opz2), &d[0], &d[1], &d[2], &d[3]);
                continue;
            }
            for (j = 0; j < 4; j++) {
                x[j] = v[j]->sx;
                y[j] = v[j]->sy;
            }
            ps_emit(&f, 4, x, y, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
        }
    }
#undef SV
#undef MV
#undef NV
}

/* ---- modern: camera space, perspective, depth, fog per pixel --------------------------------------- */

static MVertex *m_verts;
static int m_cap;

static int m_key(const RModelPart *m, const MVertex *const *v, int n, int depth_bias) {
    double z = 0.0;
    int k, s;

    for (k = 0; k < n; k++) {
        z += v[k]->z;
    }
    z = floor(z);
    z = z < -2.0e9 ? -2.0e9 : z > 2.0e9 ? 2.0e9 : z;
    s = (int)z;
    return m->ot_base + (n == 4 ? s >> 7 : (s >> 5) / 3) + depth_bias;
}

/* a face retail split (mesh_div's NCLIP test on the screen vertices) gets clut_base, as retail
 * does (docs/M2_RENDERER_PLAN.md section 6, decision 5) */
static r_u16 m_clut(const Part *o, r_u32 uv0_clut, int split) {
    return (r_u16)((uv0_clut >> 16) + (split ? o->m->clut_base : 0));
}

/* ---- M2h: the part's pose between two ticks ---------------------------------------------------------- */

/* the pose the part drawer had (model space -> camera space), from the GTE's integers (scaled by a power of
 * two: the vertices come out as from the integers) */
static void part_pose(const RModelPart *m, RPose *p) {
    int i, j;

    for (i = 0; i < 3; i++) {
        p->t[i] = (double)m->tr[i];
        for (j = 0; j < 3; j++) {
            p->m[i][j] = (double)m->rt[i][j] / 4096.0;
        }
    }
}

/* the previous tick's part that pairs with this one (same identity, the same mesh), or NULL */
static const RModelPart *part_prev(const RChunk *chunk, const RChunk *prev) {
    const RModelPart *m = render_chunk_payload(chunk), *p;

    if (prev == NULL || prev->size < sizeof *p) {
        return NULL;
    }
    p = render_chunk_payload(prev);
    if (p->size > prev->size || p->camera != m->camera || p->layer != m->layer || p->part != m->part ||
            p->model != m->model) {
        return NULL;
    }
    return p;
}

/* how far the pose interpolates (0..1: from the previous tick's; 1: the latest's), the camera-space pose to
 * draw and its world pose (*world_ok: there is a camera). Hands are camera space: they interpolate there. */
static double part_interp(const RDrawCtx *ctx, const RChunk *chunk, const RModelPart *pm, RPose *cam, RPose *world,
    int *world_ok) {
    const RInterp *ip = ctx->ip;
    const RModelPart *m = render_chunk_payload(chunk);
    int hands = R_ID_KIND(chunk->id) == R_KIND_HANDS || m->layer == R_LAYER_HANDS;
    RPose cur, prv, wc, wp;
    double s = 1.0, d2 = 0.0;
    int i;

    part_pose(m, &cur);
    *cam = cur;
    *world_ok = 0;
    if (ip == NULL || ip->snap || m->camera) {
        return 1.0;
    }
    if (hands) {
        /* camera space, by slot */
        if (ip->on && pm != NULL) {
            part_pose(pm, &prv);
            for (i = 0; i < 3; i++) {
                double d = cur.t[i] - prv.t[i];

                d2 += d * d;
            }
            if (d2 <= R_SNAP_PART_DIST * R_SNAP_PART_DIST) {
                s = ip->t;
                render_pose_lerp(&prv, &cur, s, cam);
            }
        }
        return s;
    }
    if (!ip->cur.valid) {
        return 1.0;
    }
    render_pose_to_world(&ip->cur, &cur, &wc);
    *world = wc;
    *world_ok = 1;
    if (!ip->on) {
        return 1.0; /* (the tick itself: drawn from the integers) */
    }
    if (pm != NULL && ip->prev.valid) {
        part_pose(pm, &prv);
        render_pose_to_world(&ip->prev, &prv, &wp);
        for (i = 0; i < 3; i++) {
            double d = wc.t[i] - wp.t[i];

            d2 += d * d;
        }
        if (d2 <= R_SNAP_PART_DIST * R_SNAP_PART_DIST) {
            s = ip->t;
            render_pose_lerp(&wp, &wc, s, world);
        }
    }
    /* a new identity, or one that jumped: the latest pose, seen from the picture's camera */
    render_pose_to_camera(&ip->view, world, cam);
    return s;
}

int render_model_pose(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RPose *cam, RPose *world,
    int *world_ok) {
    const RModelPart *m;

    if (chunk->emitter != R_EMIT_MODEL || chunk->size < sizeof *m) {
        return 0;
    }
    m = render_chunk_payload(chunk);
    if (m->size > chunk->size) {
        return 0;
    }
    (void)part_interp(ctx, chunk, part_prev(chunk, prev), cam, world, world_ok);
    return 1;
}

/* A decal: an area object's or ground item's part whose vertices all lie in one plane (within a unit), such as
 * the painted writing of area 4, a flat quad set on a wall. Retail draws it over the wall by the OT alone: the
 * world's key is a face's farthest corner, a model's its mean depth, so a part lying in the wall's plane always
 * comes after the wall. The depth buffer has no such order: the part's pose comes from the GTE's 12-bit matrices
 * and wobbles by a unit around the wall's plane (-0.3 .. +0.9 units at 3,300 in area 4), and the wall won the
 * depth test whenever it was behind (decal-zfight, docs/M2_MODELS.md section 4). Solid parts and creatures are
 * not decals: only something flat can lie in a surface. */
static int part_is_decal(const Part *o) {
    const RModelPart *m = o->m;
    const RWorldVec *a, *b;
    double n[3], len, d, far2 = 0.0;
    int k, ib = 0, ic = -1;

    if ((o->kind != R_KIND_OBJECT && o->kind != R_KIND_ITEM) || m->n_vertices < 3) {
        return 0;
    }
    /* the plane through the first vertex, the one farthest from it and the one farthest off that line */
    a = part_vertex(o, 0);
    for (k = 1; k < m->n_vertices; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
        double dx = v->x - a->x, dy = v->y - a->y, dz = v->z - a->z, d2 = dx * dx + dy * dy + dz * dz;

        if (d2 > far2) {
            far2 = d2;
            ib = k;
        }
    }
    if (far2 < 1.0) {
        return 0;
    }
    b = part_vertex(o, (unsigned)ib * 8u);
    len = 0.0;
    for (k = 1; k < m->n_vertices; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
        double ux = b->x - a->x, uy = b->y - a->y, uz = b->z - a->z;
        double wx = v->x - a->x, wy = v->y - a->y, wz = v->z - a->z;
        double cx = uy * wz - uz * wy, cy = uz * wx - ux * wz, cz = ux * wy - uy * wx, l2 = cx * cx + cy * cy + cz * cz;

        if (l2 > len) {
            len = l2;
            ic = k;
            n[0] = cx;
            n[1] = cy;
            n[2] = cz;
        }
    }
    /* (|n| = |ab| times the third vertex's distance off the line ab: under a unit, a line, no plane) */
    if (ic < 0 || len < far2) {
        return 0;
    }
    len = sqrt(len);
    for (k = 0; k < m->n_vertices; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);

        d = (n[0] * (v->x - a->x) + n[1] * (v->y - a->y) + n[2] * (v->z - a->z)) / len;
        if (d > 1.0 || d < -1.0) {
            return 0;
        }
    }
    return 1;
}

/* shadows, decals and faces lying in a world face are pulled toward the eye along the view ray (the picture
 * does not move) so the depth test keeps them over the surface they lie on: 4 + z/512 units, several times the
 * GTE pose's wobble (a unit at 3,300; it grows with the distance, as the depth buffer's step does) and far less
 * than a wall's thickness */
static void pull_to_eye(double *x, double *y, double *z) {
    if (*z > 64.0) {
        double s = (*z - (4.0 + *z / 512.0)) / *z;

        *x *= s;
        *y *= s;
        *z *= s;
    }
}

/* ---- door-zfight: model faces lying in a world face -------------------------------------------------- */

/* A model's face can lie in the plane of a world face as well as a whole flat part can: a closed door (model
 * 131, drawn as a creature: the doors are vis_table_a entries) stands in its doorway with its front in the plane
 * of the doorway's own faces (the door block's frame and its picture of the closed door), within a unit or two.
 * Retail draws whichever the OT puts last: the world's key is a face's farthest corner, a model's its mean, both
 * land in the same few OT slots, and the order flips as the view turns (the PS1 look and the oracle show the
 * doorway's faces over the door's frame in some views and the door in others). With the depth buffer the GTE
 * pose's wobble decided: the door was up to 2.5 units in front of its doorway in some views and up to 1.1 behind
 * in others, where the doorway won. So a face of a creature, area object or ground item that lies in a visible
 * opaque world face (facing the same way, every corner within 3 units of its plane, overlapping it) is pulled
 * toward the eye like a decal and stays over it. Only such faces move, by far less than a wall's thickness, into
 * the open space in front of the world face they lie in: the part's other faces keep their depth, so nothing
 * shows through a wall. The world is drawn before the models (world_render_frame: world_draw, then
 * world_draw_creatures, world_draw_objects, world_draw_ground_items), so its faces are in the draw list when the
 * parts come (the hands come before the world, but they are their own layer and not tested). */
typedef struct {
    float lo[3], hi[3];    /* the face's box, camera space */
    double n[3], d;        /* its plane: n . p = d, n the unit normal of corners 0 1 2 (m_det's order) */
} Surface;

static Surface *surf;
static int surf_n, surf_cap;
static int *surf_near;
static int surf_near_n, surf_near_cap;
static const RDrawList *surf_list;
static unsigned int surf_build;

#define SURFACE_DIST 3.0       /* a face's corners at most this far from the world face's plane */
#define SURFACE_COS 0.995      /* and its normal within about 6 degrees of the world face's */

static int plane_of(const float *a, const float *b, const float *c, double n[3], double *d) {
    double u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, w[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] }, l;

    n[0] = u[1] * w[2] - u[2] * w[1];
    n[1] = u[2] * w[0] - u[0] * w[2];
    n[2] = u[0] * w[1] - u[1] * w[0];
    l = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(l > 1e-6)) {
        return 0;
    }
    n[0] /= l;
    n[1] /= l;
    n[2] /= l;
    *d = n[0] * a[0] + n[1] * a[1] + n[2] * a[2];
    return 1;
}

/* the picture's opaque world faces (once a picture: the list's build count) */
static void surfaces_collect(const RDrawList *out) {
    int k, j, c;

    if (surf_list == out && surf_build == out->build) {
        return;
    }
    surf_list = out;
    surf_build = out->build;
    surf_n = 0;
    for (k = 0; k < out->count; k++) {
        const RPrim *p = &out->prims[k];
        int nv = (p->flags & R_PRIM_QUAD) ? 4 : 3;
        Surface *s;

        if (p->path != R_PATH_WORLD || p->space != R_SPACE_VIEW || p->layer != R_LAYER_SCENE ||
                (p->flags & (R_PRIM_SEMI | R_PRIM_NO_DEPTH))) {
            continue;
        }
        if (surf_n == surf_cap) {
            int cap = surf_cap ? surf_cap * 2 : 1024;
            Surface *q = realloc(surf, (size_t)cap * sizeof *q);

            if (q == NULL) {
                return;
            }
            surf = q;
            surf_cap = cap;
        }
        s = &surf[surf_n];
        if (!plane_of(&p->v[0].x, &p->v[1].x, &p->v[2].x, s->n, &s->d)) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            s->lo[c] = s->hi[c] = (&p->v[0].x)[c];
        }
        for (j = 1; j < nv; j++) {
            for (c = 0; c < 3; c++) {
                float x = (&p->v[j].x)[c];

                s->lo[c] = x < s->lo[c] ? x : s->lo[c];
                s->hi[c] = x > s->hi[c] ? x : s->hi[c];
            }
        }
        surf_n++;
    }
}

/* the world faces near a part (its camera-space box, grown by SURFACE_DIST): the candidates for its faces */
static int surfaces_near(const MVertex *v, int n) {
    float lo[3], hi[3];
    int k, c;

    surf_near_n = 0;
    if (n <= 0 || surf_n == 0) {
        return 0;
    }
    lo[0] = hi[0] = v[0].x;
    lo[1] = hi[1] = v[0].y;
    lo[2] = hi[2] = v[0].z;
    for (k = 1; k < n; k++) {
        const float p[3] = { v[k].x, v[k].y, v[k].z };

        for (c = 0; c < 3; c++) {
            lo[c] = p[c] < lo[c] ? p[c] : lo[c];
            hi[c] = p[c] > hi[c] ? p[c] : hi[c];
        }
    }
    for (k = 0; k < surf_n; k++) {
        const Surface *s = &surf[k];

        for (c = 0; c < 3; c++) {
            if (s->lo[c] > hi[c] + SURFACE_DIST || s->hi[c] < lo[c] - SURFACE_DIST) {
                break;
            }
        }
        if (c < 3) {
            continue;
        }
        if (surf_near_n == surf_near_cap) {
            int cap = surf_near_cap ? surf_near_cap * 2 : 64;
            int *q = realloc(surf_near, (size_t)cap * sizeof *q);

            if (q == NULL) {
                break;
            }
            surf_near = q;
            surf_near_cap = cap;
        }
        surf_near[surf_near_n++] = k;
    }
    return surf_near_n;
}

/* the face lies in one of the part's nearby world faces */
static int face_on_surface(const MVertex *const *v, int n) {
    double fn[3], fd;
    float lo[3], hi[3];
    int k, j, c;

    if (surf_near_n == 0 || !plane_of(&v[0]->x, &v[1]->x, &v[2]->x, fn, &fd)) {
        return 0;
    }
    for (c = 0; c < 3; c++) {
        lo[c] = hi[c] = (&v[0]->x)[c];
    }
    for (j = 1; j < n; j++) {
        for (c = 0; c < 3; c++) {
            float x = (&v[j]->x)[c];

            lo[c] = x < lo[c] ? x : lo[c];
            hi[c] = x > hi[c] ? x : hi[c];
        }
    }
    for (k = 0; k < surf_near_n; k++) {
        const Surface *s = &surf[surf_near[k]];

        if (fn[0] * s->n[0] + fn[1] * s->n[1] + fn[2] * s->n[2] < SURFACE_COS) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            if (s->lo[c] > hi[c] + 1.0f || s->hi[c] < lo[c] - 1.0f) {
                break;
            }
        }
        if (c < 3) {
            continue;
        }
        for (j = 0; j < n; j++) {
            double e = s->n[0] * v[j]->x + s->n[1] * v[j]->y + s->n[2] * v[j]->z - s->d;

            if (e > SURFACE_DIST || e < -SURFACE_DIST) {
                break;
            }
        }
        if (j == n) {
            return 1;
        }
    }
    return 0;
}

/* m_emit, a face lying in a world face pulled toward the eye first */
static void m_emit_part(const MFace *f, int n, const MVertex *const *v, const uint8_t (*uv)[2], const uint8_t (*c)[3],
    int gouraud) {
    if (face_on_surface(v, n)) {
        MVertex q[4];
        const MVertex *qv[4];
        int k;

        for (k = 0; k < n; k++) {
            double x = v[k]->x, y = v[k]->y, z = v[k]->z;

            pull_to_eye(&x, &y, &z);
            q[k].x = (float)x;
            q[k].y = (float)y;
            q[k].z = (float)z;
            qv[k] = &q[k];
        }
        m_emit(f, n, qv, uv, c, gouraud);
        return;
    }
    m_emit(f, n, v, uv, c, gouraud);
}

/* ---- decal-embed: a decal set into the wall it is drawn on, lifted by its OT depth bias ---------------- */

/* Some decals are not in their wall's plane but inside the wall: area 27's red writing (object model 477, the
 * same picture as area 4's) lies in the plane of the upper wall, 120 units behind the face of the lower wall
 * that steps out under it, where it shows. Retail draws it there by the object's OT depth bias (`depth_bias` -5
 * in its area record: world_draw_objects sets sp->ot 5 slots, 160 units of camera z, nearer): the wall's key is
 * its farthest corner, the writing's its mean depth minus 160, so it always comes after the wall. The depth
 * buffer knows no OT, the wall won, and the writing was gone (walltext-invisible). So a decal with a negative OT
 * bias that lies behind an opaque world face of the picture, parallel to it (within about 6 degrees), seen
 * through it (its corners' view rays meet the face's plane inside the face's box) and no deeper than the bias
 * (each corner's camera z behind the face's plane along its view ray, 32 units a slot) is pulled toward the eye
 * by that depth as well as the usual 4 + z/512: it lands just in front of the face, as a decal lying in it
 * would. Only decals the game itself lifts move, and only out of a face they are embedded in by less than the
 * game's own lift; a decal behind a face it does not run parallel to (a corner, a pillar's side) stays hidden.
 * Returns the depth (camera z), 0 when the decal lies in no such face. */
static double decal_embed_depth(const MVertex *v, int n, double bound) {
    double pn[3] = { 0.0, 0.0, 0.0 }, far2 = 0.0, len = 0.0, best = 0.0;
    int k, j, c, ib = 0;

    if (n < 3 || surf_n == 0 || !(bound > 0.0)) {
        return 0.0;
    }
    /* the part's plane in camera space: vertex 0, the one farthest from it, the one farthest off that line */
    for (k = 1; k < n; k++) {
        double dx = v[k].x - v[0].x, dy = v[k].y - v[0].y, dz = v[k].z - v[0].z, d2 = dx * dx + dy * dy + dz * dz;

        if (d2 > far2) {
            far2 = d2;
            ib = k;
        }
    }
    for (k = 1; k < n; k++) {
        double ux = v[ib].x - v[0].x, uy = v[ib].y - v[0].y, uz = v[ib].z - v[0].z;
        double wx = v[k].x - v[0].x, wy = v[k].y - v[0].y, wz = v[k].z - v[0].z;
        double cx = uy * wz - uz * wy, cy = uz * wx - ux * wz, cz = ux * wy - uy * wx, l2 = cx * cx + cy * cy + cz * cz;

        if (l2 > len) {
            len = l2;
            pn[0] = cx;
            pn[1] = cy;
            pn[2] = cz;
        }
    }
    if (!(far2 > 1.0) || !(len > far2)) {
        return 0.0;
    }
    len = sqrt(len);
    for (c = 0; c < 3; c++) {
        pn[c] /= len;
    }
    for (k = 0; k < surf_n; k++) {
        const Surface *s = &surf[k];
        double dot = pn[0] * s->n[0] + pn[1] * s->n[1] + pn[2] * s->n[2], deepest = 0.0;
        float lo[3] = { 0.0f, 0.0f, 0.0f }, hi[3] = { 0.0f, 0.0f, 0.0f };

        if ((dot < 0.0 ? -dot : dot) < SURFACE_COS || (s->d < 1.0 && s->d > -1.0)) {
            continue;
        }
        for (j = 0; j < n; j++) {
            double nv = s->n[0] * v[j].x + s->n[1] * v[j].y + s->n[2] * v[j].z, t, q[3], deficit;

            /* the corner's view ray meets the face's plane at t (t > 0: in front of the eye; t < 1: before the
             * corner, which is behind the face) */
            if (nv < 1e-9 && nv > -1e-9) {
                break;
            }
            t = s->d / nv;
            q[0] = v[j].x * t;
            q[1] = v[j].y * t;
            q[2] = v[j].z * t;
            deficit = v[j].z - q[2];
            if (!(t > 0.0) || q[2] < 16.0 || deficit > bound) {
                break;
            }
            deepest = deficit > deepest ? deficit : deepest;
            for (c = 0; c < 3; c++) {
                float x = (float)q[c];

                lo[c] = (j == 0 || x < lo[c]) ? x : lo[c];
                hi[c] = (j == 0 || x > hi[c]) ? x : hi[c];
            }
        }
        /* not seen through this face, deeper than the bias, or lying in it (the plain decal pull does) */
        if (j < n || deepest <= SURFACE_DIST) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            if (s->lo[c] > hi[c] + 1.0f || s->hi[c] < lo[c] - 1.0f) {
                break;
            }
        }
        if (c == 3 && deepest > best) {
            best = deepest;
        }
    }
    return best;
}

static void modern_part(const Part *o, const RPose *pose, const RModelPart *pm, double s, RDrawList *out) {
    const RModelPart *m = o->m;
    int n = m->n_vertices, k, j, semi = part_semi(m), div = m->drawer == R_MODEL_DIV;
    r_u32 abr = part_abr(m);
    double pull = 0.0, embed;
    /* M2h: vertex-animated parts (the posed vertices change) lerp their vertices when the counts match */
    const RWorldVec *pv = pm != NULL && s < 1.0 && pm->n_vertices == m->n_vertices
                              ? (const RWorldVec *)(const void *)((const unsigned char *)pm + pm->vertices)
                              : NULL;
    MFace f;

    if (n > m_cap) {
        MVertex *p = realloc(m_verts, (size_t)n * sizeof *p);

        if (p == NULL) {
            return;
        }
        m_verts = p;
        m_cap = n;
    }
    /* shadows lie on the floor and decals on a wall or floor: the whole part pulled toward the eye */
    if (o->kind == R_KIND_SHADOW || part_is_decal(o)) {
        pull = 1.0;
    }
    /* decal-embed: a decal the game lifts by its OT bias, set into a world face, comes out in front of it */
    embed = 0.0;
    if (pull != 0.0 && o->kind != R_KIND_SHADOW && m->ot_base < 0 && m->layer == R_LAYER_SCENE && !m->camera) {
        for (k = 0; k < n; k++) {
            const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
            MVertex *c = &m_verts[k];
            double vx = v->x, vy = v->y, vz = v->z;

            if (pv != NULL) {
                vx = pv[k].x + (vx - pv[k].x) * s;
                vy = pv[k].y + (vy - pv[k].y) * s;
                vz = pv[k].z + (vz - pv[k].z) * s;
            }
            c->x = (float)(pose->t[0] + (pose->m[0][0] * vx + pose->m[0][1] * vy + pose->m[0][2] * vz));
            c->y = (float)(pose->t[1] + (pose->m[1][0] * vx + pose->m[1][1] * vy + pose->m[1][2] * vz));
            c->z = (float)(pose->t[2] + (pose->m[2][0] * vx + pose->m[2][1] * vy + pose->m[2][2] * vz));
        }
        surfaces_collect(out);
        embed = decal_embed_depth(m_verts, n, 32.0 * -m->ot_base);
    }
    for (k = 0; k < n; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
        MVertex *c = &m_verts[k];
        double vx = v->x, vy = v->y, vz = v->z, x, y, z;

        if (pv != NULL) {
            vx = pv[k].x + (vx - pv[k].x) * s;
            vy = pv[k].y + (vy - pv[k].y) * s;
            vz = pv[k].z + (vz - pv[k].z) * s;
        }
        x = pose->t[0] + (pose->m[0][0] * vx + pose->m[0][1] * vy + pose->m[0][2] * vz);
        y = pose->t[1] + (pose->m[1][0] * vx + pose->m[1][1] * vy + pose->m[1][2] * vz);
        z = pose->t[2] + (pose->m[2][0] * vx + pose->m[2][1] * vy + pose->m[2][2] * vz);

        if (pull != 0.0 && embed > 0.0 && z > 64.0) {
            double sc = (z - (4.0 + z / 512.0) - embed) / z;

            x *= sc;
            y *= sc;
            z *= sc;
        } else if (pull != 0.0) {
            pull_to_eye(&x, &y, &z);
        }
        c->x = (float)x;
        c->y = (float)y;
        c->z = (float)z;
    }
    /* door-zfight: the other parts of creatures (the doors are creatures: vis_table_a), area objects and ground
     * items, face by face against the world faces near them */
    surf_near_n = 0;
    if (pull == 0.0 && (o->kind == R_KIND_CREATURE || o->kind == R_KIND_OBJECT || o->kind == R_KIND_ITEM) &&
            m->layer == R_LAYER_SCENE && !m->camera) {
        surfaces_collect(out);
        surfaces_near(m_verts, n);
    }
    memset(&f, 0, sizeof f);
    f.out = out;
    f.path = m->path;
    f.layer = m->layer;
    f.fog = 1;
#define MVV(index) (((unsigned)(index) + 8u > (unsigned)n * 8u) ? &m_verts[0] : &m_verts[(index) / 8u])
#define SV(index) part_screen(o, (index))
#define NV(index) part_normal(o, (index))
    {
        const RWorldFT3 *fc = faces_ft3(o);

        for (k = 0; k < m->n_ft3; k++, fc++) {
            const MVertex *v[3] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2) };
            uint8_t uv[4][2], c[1][3];

            if (!(m_det(v[0], v[1], v[2]) > 0.0)) {
                continue;
            }
            m_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            f.clut = m_clut(o, fc->uv0_clut, div && ps_nclip(SV(fc->i0), SV(fc->i1), SV(fc->i2)) > 16384);
            f.ot_key = m_key(m, v, 3, fc->depth_bias);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, 0);
            rg_nccs(&o->light, NV(fc->normal), m->rgb, c[0]);
            m_emit_part(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
        }
    }
    {
        const RWorldFT4 *fc = faces_ft4(o);

        for (k = 0; k < m->n_ft4; k++, fc++) {
            const MVertex *v[4] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2), MVV(fc->i3) };
            uint8_t uv[4][2], c[1][3];

            if (!(m_det(v[0], v[1], v[2]) > 0.0) && !(m_det(v[3], v[1], v[2]) < 0.0)) {
                continue;
            }
            m_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            f.clut = m_clut(o, fc->uv0_clut,
                div && (ps_nclip(SV(fc->i0), SV(fc->i1), SV(fc->i2)) > 16384 ||
                           ps_nclip(SV(fc->i3), SV(fc->i1), SV(fc->i2)) < -16384));
            f.ot_key = m_key(m, v, 4, fc->depth_bias);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, fc->uv3);
            rg_nccs(&o->light, NV(fc->normal), m->rgb, c[0]);
            m_emit_part(&f, 4, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
        }
    }
    {
        const RWorldGT3 *fc = faces_gt3(o);

        for (k = 0; k < m->n_gt3; k++, fc++) {
            const MVertex *v[3] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2) };
            const RWorldVec *nv[3] = { NV(fc->n0), NV(fc->n1), NV(fc->n2) };
            uint8_t uv[4][2], c[3][3];

            if (!(m_det(v[0], v[1], v[2]) > 0.0)) {
                continue;
            }
            m_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            f.clut = m_clut(o, fc->uv0_clut, div && ps_nclip(SV(fc->i0), SV(fc->i1), SV(fc->i2)) > 16384);
            f.ot_key = m_key(m, v, 3, fc->depth_bias);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, 0);
            for (j = 0; j < 3; j++) {
                rg_nccs(&o->light, nv[j], m->rgb, c[j]);
            }
            m_emit_part(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
        }
    }
    {
        const RWorldGT4 *fc = faces_gt4(o);

        for (k = 0; k < m->n_gt4; k++, fc++) {
            const MVertex *v[4] = { MVV(fc->i0), MVV(fc->i1), MVV(fc->i2), MVV(fc->i3) };
            const RWorldVec *nv[4] = { NV(fc->n0), NV(fc->n1), NV(fc->n2), NV(fc->n3) };
            uint8_t uv[4][2], c[4][3];

            if (!(m_det(v[0], v[1], v[2]) > 0.0) && !(m_det(v[3], v[1], v[2]) < 0.0)) {
                continue;
            }
            m_material(&f, fc->uv0_clut, fc->uv1_tpage | abr, fc->code | semi);
            f.clut = m_clut(o, fc->uv0_clut,
                div && (ps_nclip(SV(fc->i0), SV(fc->i1), SV(fc->i2)) > 16384 ||
                           ps_nclip(SV(fc->i3), SV(fc->i1), SV(fc->i2)) < -16384));
            f.ot_key = m_key(m, v, 4, fc->depth_bias);
            uv_words(uv, fc->uv0_clut, fc->uv1_tpage, fc->uv2, fc->uv3);
            for (j = 0; j < 4; j++) {
                rg_nccs(&o->light, nv[j], m->rgb, c[j]);
            }
            m_emit_part(&f, 4, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
        }
    }
#undef MVV
#undef SV
#undef NV
}

void render_model_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out) {
    Part o;

    /* M2h: a part pairs by (kind, slot, model, part) and its rank (render_find_pair_nth) and interpolates its
     * pose (part_interp) */
    if (!part_open(chunk, &o)) {
        return;
    }
    if (o.m->path == R_PATH_EFFECT && !ST_RENDER_EFFECT_MODELS) {
        return;
    }
    /* camera-space parts (model_draw without a view matrix: effects only) hand the face loops camera
     * x/y as screen coordinates */
    if (ctx->settings->ps1_look) {
        ps_part(&o, ctx->cur, out);
    } else if (o.m->camera) {
        /* modern: the replay too (these are screen-space sprites: MODEL_TRANSFORM's x and y are the
         * screen position, no projection), ordered by their OT key after the opaque scene, without
         * depth (a screen-space primitive has no camera z to test) */
        int first = out->count, k;

        ps_part(&o, ctx->cur, out);
        for (k = first; k < out->count; k++) {
            out->prims[k].flags |= R_PRIM_NO_DEPTH;
        }
    } else {
        const RModelPart *pm = part_prev(chunk, prev);
        RPose cam, world;
        int world_ok;
        double s = part_interp(ctx, chunk, pm, &cam, &world, &world_ok);

        modern_part(&o, &cam, s < 1.0 ? pm : NULL, s, out);
    }
}
