/*
 * The native world (M2c): what the world_draw hooks record (game/render/st_render_world.c) and the
 * world emitter draws (port/render/render_world.c). docs/M2_WORLD.md is the guide.
 *
 * One R_EMIT_WORLD chunk per tick, identity R_ID(R_KIND_WORLD, 0, 0, 0), holds everything the
 * retail drawers (src/game/world/world_draw_far.c, world_draw_near.c) were given:
 *  - the camera: the eye world_transform_parts subtracts, viewer.rotation, world_state.view_matrix
 *    and its four quarter turns, and the GTE's projection (H, OFX, OFY);
 *  - the lighting: the four light matrices (one per quarter turn), the colour matrix, the back and
 *    far colours as the GTE holds them, the depth-cue range and the NCCS input colour (part_rgb),
 *    MESH_MODE (the tints);
 *  - the blocks retail drew this tick (vis_lists after vis_cull_by_range), in vis_lists order, each
 *    with its identity (the vis_records index), mesh, quarter turn, band (draw_flags), cell origin
 *    and the camera translation world_transform_parts computed (with its 16-bit halving);
 *  - each distinct mesh once: its model-space vertices, normals and face records, copied (faces
 *    are re-read every tick);
 *  - the potentially visible set before the view wedge and the range cut (vis_build_visible), and
 *    the range values, and the PVS blocks retail did not draw (after the drawn ones, with their
 *    meshes), for the extended draw distance (M2e).
 * Offsets are bytes from the start of the payload.
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_RENDER_WORLD_H
#define PORT_RENDER_WORLD_H

#include <port/render_record.h>

#ifdef __cplusplus
extern "C" {
#endif

/* an SVECTOR: model-space vertices and normals (normals: 4096 = 1.0) */
typedef struct {
    short x, y, z, pad;
} RWorldVec;

/* the face records of src/game/model/mesh.h (MeshFaceFT3 ...), byte for byte. Vertex indices are byte
 * offsets into the mesh's vertices (8 bytes each), normal indices byte offsets into its normals.
 * uv0_clut: u0, v0 in the low half, the CLUT halfword in the high one; uv1_tpage: u1, v1 and the
 * tpage halfword. code: the GPU code's low bits (bit 0 raw texture, bit 1 semi-transparent). */
typedef struct {
    r_u32 uv0_clut, uv1_tpage;
    r_u16 uv2;
    signed char depth_bias;
    r_u8 code;
    r_u16 normal;
    r_u16 i0, i1, i2;
} RWorldFT3; /* 20 bytes */
typedef struct {
    r_u32 uv0_clut, uv1_tpage;
    r_u16 uv2;
    signed char depth_bias;
    r_u8 code;
    r_u16 uv3, unk0e;
    r_u16 normal;
    r_u16 i0, i1, i2, i3;
} RWorldFT4; /* 28 */
typedef struct {
    r_u32 uv0_clut, uv1_tpage;
    r_u16 uv2;
    signed char depth_bias;
    r_u8 code;
    r_u16 n0, i0, n1, i1, n2, i2;
} RWorldGT3; /* 24 */
typedef struct {
    r_u32 uv0_clut, uv1_tpage;
    r_u16 uv2;
    signed char depth_bias;
    r_u8 code;
    r_u16 uv3, unk0e;
    r_u16 n0, i0, n1, i1, n2, i2, n3, i3;
} RWorldGT4; /* 32 */

typedef struct {
    r_u16 part;            /* the area model's part (vis_records[].part) */
    r_u16 n_vertices, n_normals;
    r_u16 n_ft3, n_ft4, n_gt3, n_gt4; /* faces, stored in this order (FT3, FT4, GT3, GT4) */
    r_u16 pad;
    r_u32 vertices, normals, faces; /* payload offsets */
} RWorldMesh;

typedef struct {
    r_u16 id;              /* the vis_records index (0..511): the block's identity across ticks */
    r_u16 mesh;            /* index into the meshes */
    r_u8 part, turn;       /* quarter turn about y, 0..3 */
    r_u8 draw_flags;       /* vis_records[].draw_flags: (& 3) the near drawers (depth-cued, subdivided),
                              else the far ones (NCCS only, no depth cue) */
    r_u8 pad;
    int cell[3];           /* the block's origin in world units (cell << 12, y with its y_offset) */
    int trans[3];          /* world_transform_parts' camera-space translation (retail's, halved) */
} RWorldBlock;

enum {
    R_WORLD_TINT_A = 2,    /* MESH_TINT_A, MESH_TINT_B, MESH_TINT_SLOW (src/game/model/mesh.h) */
    R_WORLD_TINT_B = 4,
    R_WORLD_TINT_SLOW = 0x10,
};

typedef struct {
    /* the camera */
    int eye[3];            /* viewer.position + (0, bob_offset + eye_height_adjust, 0) */
    short rot[3];          /* viewer.rotation (4096 = a turn) */
    short pad0;
    short view_m[3][3];    /* world_state.view_matrix (4096 = 1.0) */
    short pad1;
    int view_t[3];
    short quarter[4][3][3]; /* world_state.view_quarter_turns: view_m times each quarter turn */
    /* the GTE's projection: H (16 bits), OFX and OFY (16.16) */
    int h, ofx, ofy;
    /* the lighting, as the GTE holds it */
    short llm[4][3][3];    /* the light matrix per quarter turn (world_state.light->light) */
    short lcm[3][3];       /* the colour matrix */
    short pad2;
    int bk[3];             /* the back colour (BK registers: colour << 4) */
    int fc[3];             /* the far colour (FC registers: colour << 4) */
    int depth_cue_near, depth_cue_far; /* the depth-cue range (camera z) */
    r_u8 rgb[3];           /* part_rgb: the NCCS input colour (128 = 1.0; flickers with the tints) */
    r_u8 mode;             /* MESH_MODE (R_WORLD_TINT_*) */
    /* the ranges vis_cull_by_range used (draw distance; M2e) */
    int range_near, range_mid, range_far; /* range_far in its squared 2048-unit measure */
    r_u16 n_blocks, n_pvs, n_meshes;
    r_u16 n_extra;         /* M2e: the PVS blocks retail did not draw, after the n_blocks drawn (their trans 0):
                              the extended draw distance (modern only) draws those in its range */
    r_u32 blocks, pvs, meshes; /* payload offsets: RWorldBlock[n_blocks + n_extra], r_u16[n_pvs], RWorldMesh[n_meshes] */
    r_u32 size;            /* the payload's size */
} RWorldView;

#ifdef __cplusplus
}
#endif

#endif
