/*
 * Helpers the native renderer's game-side hooks share (game/render/st_render_world.c, M2c, and
 * st_render_model.c, M2d): plain copies and the sizes of a mesh part's arrays. Hook rules
 * (docs/M2_CORE.md "Hooks"): no library calls, so these are hand-written loops.
 *
 * Include after the decomp's headers (MeshHeader and the face records, game/model/mesh.h).
 */
#ifndef ST_RENDER_MESH_H
#define ST_RENDER_MESH_H

__attribute__((unused)) static r_u32 st_render_align8(r_u32 n) {
    return (n + 7u) & ~7u;
}

__attribute__((unused)) static void st_render_copy(void *to, const void *from, r_u32 n) {
    u8 *d = to;
    const u8 *s = from;

    while (n--) {
        *d++ = *s++;
    }
}

/* the bytes of a part's normals the faces reference: one past the highest normal offset */
__attribute__((unused)) static r_u32 st_render_normal_bytes(const MeshHeader *h, const u8 *faces) {
    r_u32 top = 0;
    int k;
    const MeshFaceFT3 *f3 = (const MeshFaceFT3 *)faces;
    const MeshFaceFT4 *f4 = (const MeshFaceFT4 *)(f3 + h->n_ft3);
    const MeshFaceGT3 *g3 = (const MeshFaceGT3 *)(f4 + h->n_ft4);
    const MeshFaceGT4 *g4 = (const MeshFaceGT4 *)(g3 + h->n_gt3);

#define ST_RENDER_TOP(o)                                                                           \
    do {                                                                                           \
        if ((r_u32)(o) + 8u > top) {                                                               \
            top = (r_u32)(o) + 8u;                                                                 \
        }                                                                                          \
    } while (0)
    for (k = 0; k < h->n_ft3; k++) {
        ST_RENDER_TOP(f3[k].normal);
    }
    for (k = 0; k < h->n_ft4; k++) {
        ST_RENDER_TOP(f4[k].normal);
    }
    for (k = 0; k < h->n_gt3; k++) {
        ST_RENDER_TOP(g3[k].n0);
        ST_RENDER_TOP(g3[k].n1);
        ST_RENDER_TOP(g3[k].n2);
    }
    for (k = 0; k < h->n_gt4; k++) {
        ST_RENDER_TOP(g4[k].n0);
        ST_RENDER_TOP(g4[k].n1);
        ST_RENDER_TOP(g4[k].n2);
        ST_RENDER_TOP(g4[k].n3);
    }
#undef ST_RENDER_TOP
    return top;
}

__attribute__((unused)) static r_u32 st_render_face_bytes(const MeshHeader *h) {
    return h->n_ft3 * sizeof(MeshFaceFT3) + h->n_ft4 * sizeof(MeshFaceFT4) + h->n_gt3 * sizeof(MeshFaceGT3) +
           h->n_gt4 * sizeof(MeshFaceGT4);
}

/* a 3x3 GTE matrix from five control registers starting at `reg` (RT 0, LLM 8, LCM 16): two
 * halfwords each, the last one alone */
__attribute__((unused)) static void st_render_gte_matrix(short to[3][3], unsigned reg) {
    int k;
    unsigned int v;

    for (k = 0; k < 9; k++) {
        v = stgte_cfc2(reg + (unsigned)k / 2u);
        to[k / 3][k % 3] = (short)((k & 1) ? v >> 16 : v);
    }
}

#endif
