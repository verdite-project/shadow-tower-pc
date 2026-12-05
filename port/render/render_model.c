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
 *   switches between the fogged and unfogged drawers with its distance. Shadows are pulled a few
 *   units toward the eye (along the view ray: the picture does not move) so they do not fight the
 *   floor they lie on. The hands are their own layer (depth cleared first).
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

static void modern_part(const Part *o, RDrawList *out) {
    const RModelPart *m = o->m;
    int n = m->n_vertices, k, j, semi = part_semi(m), div = m->drawer == R_MODEL_DIV;
    r_u32 abr = part_abr(m);
    double pull = 0.0;
    MFace f;

    if (n > m_cap) {
        MVertex *p = realloc(m_verts, (size_t)n * sizeof *p);

        if (p == NULL) {
            return;
        }
        m_verts = p;
        m_cap = n;
    }
    /* shadows lie on the floor: pulled toward the eye along the view ray (the picture does not move) so
     * the depth test keeps them over it */
    if (o->kind == R_KIND_SHADOW) {
        pull = 1.0;
    }
    for (k = 0; k < n; k++) {
        const RWorldVec *v = part_vertex(o, (unsigned)k * 8u);
        MVertex *c = &m_verts[k];
        double x = m->tr[0] + (m->rt[0][0] * (double)v->x + m->rt[0][1] * (double)v->y + m->rt[0][2] * (double)v->z) / 4096.0;
        double y = m->tr[1] + (m->rt[1][0] * (double)v->x + m->rt[1][1] * (double)v->y + m->rt[1][2] * (double)v->z) / 4096.0;
        double z = m->tr[2] + (m->rt[2][0] * (double)v->x + m->rt[2][1] * (double)v->y + m->rt[2][2] * (double)v->z) / 4096.0;

        if (pull != 0.0 && z > 64.0) {
            double s = (z - (4.0 + z / 512.0)) / z;

            x *= s;
            y *= s;
            z *= s;
        }
        c->x = (float)x;
        c->y = (float)y;
        c->z = (float)z;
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
            m_emit(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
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
            m_emit(&f, 4, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 0);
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
            m_emit(&f, 3, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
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
            m_emit(&f, 4, v, (const uint8_t(*)[2])uv, (const uint8_t(*)[3])c, 1);
        }
    }
#undef MVV
#undef SV
#undef NV
}

void render_model_draw(const RDrawCtx *ctx, const RChunk *chunk, const RChunk *prev, RDrawList *out) {
    Part o;

    (void)prev; /* M2h: a part pairs by (kind, slot, model, part) and interpolates its transform */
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
        modern_part(&o, out);
    }
}
