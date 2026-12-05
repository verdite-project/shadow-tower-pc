/*
 * inline_c.h - drop-in replacement for DMPSX's INLINE_C.H (Runtime Library
 * 4.x) on top of the C GTE in gte.c.
 *
 * Every macro keeps the original name and argument meaning:
 *  - load/store macros take pointers and move little-endian 32-bit words
 *    (lwc2/swc2) or 16-bit halves (lhu/sh) at the same byte offsets as the
 *    original assembler;
 *  - gte_ldsxy*, gte_lddp, gte_SetGeom*, gte_Set*Color take values;
 *  - command macros run the exact COP2 word DMPSX emits for them.
 *
 * The packet stores (gte_stsxy3_f3 .. gte_stsxy3_gt4) write SXY0..2 into a
 * primitive. With STGTE_HAVE_LIBGPU defined they address the members x0/x1/
 * x2 of the port's POLY_* types (so a wider tag is fine); otherwise they use
 * the PS1 byte offsets (8/12/16, 8/16/24, 8/20/32).
 *
 * Coverage: all 60 INLINE_C.H macros Shadow Tower uses, plus the obvious
 * siblings (other vector slots, other sf variants). A macro that is missing
 * fails to compile rather than silently doing nothing.
 */
#ifndef ST_INLINE_C_H
#define ST_INLINE_C_H

#include "gte_stdint.h"

#include "gte.h"

static inline uint32_t stgte_rd32(const void *p, unsigned off)
{
    uint32_t v;
    __builtin_memcpy(&v, (const uint8_t *)p + off, 4);
    return v; /* hosts are little-endian, like the PS1 */
}

static inline void stgte_wr32(void *p, unsigned off, uint32_t v)
{
    __builtin_memcpy((uint8_t *)p + off, &v, 4);
}

static inline uint32_t stgte_rd16u(const void *p, unsigned off)
{
    uint16_t v;
    __builtin_memcpy(&v, (const uint8_t *)p + off, 2);
    return v;
}

static inline void stgte_wr16(void *p, unsigned off, uint32_t v)
{
    uint16_t h = (uint16_t)v;
    __builtin_memcpy((uint8_t *)p + off, &h, 2);
}

/* ---- type 1: loads ------------------------------------------------------ */

#define gte_ldv0(r0)  do { const void *p_ = (const void *)(r0); stgte_lwc2(0, p_); stgte_lwc2(1, (const uint8_t *)p_ + 4); } while (0)
#define gte_ldv1(r0)  do { const void *p_ = (const void *)(r0); stgte_lwc2(2, p_); stgte_lwc2(3, (const uint8_t *)p_ + 4); } while (0)
#define gte_ldv2(r0)  do { const void *p_ = (const void *)(r0); stgte_lwc2(4, p_); stgte_lwc2(5, (const uint8_t *)p_ + 4); } while (0)

#define gte_ldv3(r0, r1, r2) do { gte_ldv0(r0); gte_ldv1(r1); gte_ldv2(r2); } while (0)

#define gte_ldv01c(r0) do { const uint8_t *p_ = (const uint8_t *)(r0); \
    stgte_lwc2(0, p_); stgte_lwc2(1, p_ + 4); stgte_lwc2(2, p_ + 8); stgte_lwc2(3, p_ + 12); } while (0)

#define gte_ldv3c(r0) do { const uint8_t *p_ = (const uint8_t *)(r0); \
    stgte_lwc2(0, p_); stgte_lwc2(1, p_ + 4); stgte_lwc2(2, p_ + 8); \
    stgte_lwc2(3, p_ + 12); stgte_lwc2(4, p_ + 16); stgte_lwc2(5, p_ + 20); } while (0)

#define gte_ldrgb(r0)  stgte_lwc2(6, (const void *)(r0))
#define gte_ldlvl(r0)  do { const uint8_t *p_ = (const uint8_t *)(r0); \
    stgte_lwc2(9, p_); stgte_lwc2(10, p_ + 4); stgte_lwc2(11, p_ + 8); } while (0)
#define gte_ldsv(r0)   do { const void *p_ = (const void *)(r0); \
    stgte_mtc2(9, stgte_rd16u(p_, 0)); stgte_mtc2(10, stgte_rd16u(p_, 2)); stgte_mtc2(11, stgte_rd16u(p_, 4)); } while (0)
/* one column of a MATRIX into IR1..3 */
#define gte_ldclmv(r0) do { const void *p_ = (const void *)(r0); \
    stgte_mtc2(9, stgte_rd16u(p_, 0)); stgte_mtc2(10, stgte_rd16u(p_, 6)); stgte_mtc2(11, stgte_rd16u(p_, 12)); } while (0)

#define gte_lddp(r0)   stgte_mtc2(8, (uint32_t)(r0))
#define gte_ldsxy0(r0) stgte_mtc2(12, (uint32_t)(r0))
#define gte_ldsxy1(r0) stgte_mtc2(13, (uint32_t)(r0))
#define gte_ldsxy2(r0) stgte_mtc2(14, (uint32_t)(r0))
#define gte_ldsxy3(r0, r1, r2) do { uint32_t a_ = (uint32_t)(r0), b_ = (uint32_t)(r1), c_ = (uint32_t)(r2); \
    stgte_mtc2(12, a_); stgte_mtc2(14, c_); stgte_mtc2(13, b_); } while (0)
#define gte_ldsz3(r0, r1, r2) do { uint32_t a_ = (uint32_t)(r0), b_ = (uint32_t)(r1), c_ = (uint32_t)(r2); \
    stgte_mtc2(17, a_); stgte_mtc2(18, b_); stgte_mtc2(19, c_); } while (0)
#define gte_ldsz4(r0, r1, r2, r3) do { uint32_t a_ = (uint32_t)(r0), b_ = (uint32_t)(r1), c_ = (uint32_t)(r2), d_ = (uint32_t)(r3); \
    stgte_mtc2(16, a_); stgte_mtc2(17, b_); stgte_mtc2(18, c_); stgte_mtc2(19, d_); } while (0)

/* outer-product operands: IR from VECTOR r0 (ldopv2), RT diagonal from r0 (ldopv1) */
#define gte_ldopv1(r0) do { const void *p_ = (const void *)(r0); \
    uint32_t a_ = stgte_rd32(p_, 0), b_ = stgte_rd32(p_, 4), c_ = stgte_rd32(p_, 8); \
    stgte_ctc2(0, a_); stgte_ctc2(2, b_); stgte_ctc2(4, c_); } while (0)
#define gte_ldopv2(r0) do { const uint8_t *p_ = (const uint8_t *)(r0); \
    stgte_lwc2(11, p_ + 8); stgte_lwc2(9, p_); stgte_lwc2(10, p_ + 4); } while (0)

/* ---- type 1: control register setup ------------------------------------- */

static inline void stgte_set_matrix_regs(unsigned base, const void *m)
{
    uint32_t a = stgte_rd32(m, 0), b = stgte_rd32(m, 4);
    stgte_ctc2(base + 0, a);
    stgte_ctc2(base + 1, b);
    a = stgte_rd32(m, 8);
    b = stgte_rd32(m, 12);
    /* The last register holds only m33: the game passes 18-byte short[3][3]s
     * (mesh.c's lighting_load_gte), and a 32-bit load there reads two bytes past
     * the object. mat_write keeps the low half, as the hardware does. Retail's
     * DMPSX macro does the 32-bit load too; it was harmless on the PS1. */
    uint32_t c = stgte_rd16u(m, 16);
    stgte_ctc2(base + 2, a);
    stgte_ctc2(base + 3, b);
    stgte_ctc2(base + 4, c);
}

#define gte_SetRotMatrix(r0)   stgte_set_matrix_regs(0, (const void *)(r0))
#define gte_SetLightMatrix(r0) stgte_set_matrix_regs(8, (const void *)(r0))
#define gte_SetColorMatrix(r0) stgte_set_matrix_regs(16, (const void *)(r0))
#define gte_SetTransMatrix(r0) do { const void *p_ = (const void *)(r0); \
    stgte_ctc2(5, stgte_rd32(p_, 20)); stgte_ctc2(6, stgte_rd32(p_, 24)); stgte_ctc2(7, stgte_rd32(p_, 28)); } while (0)
#define gte_SetTransVector(r0) do { const void *p_ = (const void *)(r0); \
    stgte_ctc2(5, stgte_rd32(p_, 0)); stgte_ctc2(6, stgte_rd32(p_, 4)); stgte_ctc2(7, stgte_rd32(p_, 8)); } while (0)
#define gte_SetBackColor(r0, r1, r2) do { uint32_t a_ = (uint32_t)(r0) << 4, b_ = (uint32_t)(r1) << 4, c_ = (uint32_t)(r2) << 4; \
    stgte_ctc2(13, a_); stgte_ctc2(14, b_); stgte_ctc2(15, c_); } while (0)
#define gte_SetFarColor(r0, r1, r2) do { uint32_t a_ = (uint32_t)(r0) << 4, b_ = (uint32_t)(r1) << 4, c_ = (uint32_t)(r2) << 4; \
    stgte_ctc2(21, a_); stgte_ctc2(22, b_); stgte_ctc2(23, c_); } while (0)
#define gte_SetGeomOffset(r0, r1) do { uint32_t a_ = (uint32_t)(r0) << 16, b_ = (uint32_t)(r1) << 16; \
    stgte_ctc2(24, a_); stgte_ctc2(25, b_); } while (0)
#define gte_SetGeomScreen(r0) stgte_ctc2(26, (uint32_t)(r0))

/* ---- type 2: commands --------------------------------------------------- */

#define gte_rtps()   stgte_command(STGTE_RTPS)
#define gte_rtpt()   stgte_command(STGTE_RTPT)
#define gte_nclip()  stgte_command(STGTE_NCLIP)
#define gte_op0()    stgte_command(STGTE_OP0)
#define gte_op12()   stgte_command(STGTE_OP12)
#define gte_dpcs()   stgte_command(STGTE_DPCS)
#define gte_dpct()   stgte_command(STGTE_DPCT)
#define gte_intpl()  stgte_command(STGTE_INTPL)
#define gte_dcpl()   stgte_command(STGTE_DCPL)
#define gte_sqr0()   stgte_command(STGTE_SQR0)
#define gte_sqr12()  stgte_command(STGTE_SQR12)
#define gte_ncs()    stgte_command(STGTE_NCS)
#define gte_nct()    stgte_command(STGTE_NCT)
#define gte_ncds()   stgte_command(STGTE_NCDS)
#define gte_ncdt()   stgte_command(STGTE_NCDT)
#define gte_nccs()   stgte_command(STGTE_NCCS)
#define gte_ncct()   stgte_command(STGTE_NCCT)
#define gte_cdp()    stgte_command(STGTE_CDP)
#define gte_cc()     stgte_command(STGTE_CC)
#define gte_avsz3()  stgte_command(STGTE_AVSZ3)
#define gte_avsz4()  stgte_command(STGTE_AVSZ4)
#define gte_gpf0()   stgte_command(STGTE_GPF0)
#define gte_gpf12()  stgte_command(STGTE_GPF12)
#define gte_gpl0()   stgte_command(STGTE_GPL0)
#define gte_gpl12()  stgte_command(STGTE_GPL12)
#define gte_rt()     stgte_command(STGTE_RTV0TR)
#define gte_rtv0tr() stgte_command(STGTE_RTV0TR)
#define gte_rtv0()   stgte_command(STGTE_RTV0)
#define gte_rtv1()   stgte_command(STGTE_RTV1)
#define gte_rtv2()   stgte_command(STGTE_RTV2)
#define gte_rtir()   stgte_command(STGTE_RTIR)
#define gte_rtir_sf0() stgte_command(STGTE_RTIR_SF0)
#define gte_ll()     stgte_command(STGTE_LLV0)
#define gte_llv0()   stgte_command(STGTE_LLV0)
#define gte_lcir()   stgte_command(STGTE_LCIR)
#define gte_llv0bk() stgte_command(STGTE_LLV0BK)
#define gte_lcv0bk() stgte_command(STGTE_LCV0BK)
#define gte_mvmva(sf, mx, v, cv, lm) stgte_command(STGTE_MVMVA(sf, mx, v, cv, lm))

/* The _b forms differ from the plain ones only by the hazard nops DMPSX
 * leaves out; there are no hazards here. */
#define gte_rtps_b()  gte_rtps()
#define gte_rtpt_b()  gte_rtpt()
#define gte_nclip_b() gte_nclip()
#define gte_ncds_b()  gte_ncds()
#define gte_ncdt_b()  gte_ncdt()
#define gte_nccs_b()  gte_nccs()
#define gte_ncct_b()  gte_ncct()
#define gte_avsz3_b() gte_avsz3()
#define gte_avsz4_b() gte_avsz4()

/* ---- type 3: stores ----------------------------------------------------- */

#define gte_stsxy(r0)   stgte_swc2(14, (void *)(r0))
#define gte_stsxy0(r0)  stgte_swc2(12, (void *)(r0))
#define gte_stsxy1(r0)  stgte_swc2(13, (void *)(r0))
#define gte_stsxy2(r0)  stgte_swc2(14, (void *)(r0))
#define gte_stsxy01(r0, r1) do { stgte_swc2(12, (void *)(r0)); stgte_swc2(13, (void *)(r1)); } while (0)
#define gte_stsxy3(r0, r1, r2) do { stgte_swc2(12, (void *)(r0)); stgte_swc2(13, (void *)(r1)); stgte_swc2(14, (void *)(r2)); } while (0)

#ifdef STGTE_HAVE_LIBGPU
#include <LIBGPU.H>
#define STGTE_STSXY3_PRIM(type, r0) do { type *q_ = (type *)(r0); \
    stgte_swc2(12, &q_->x0); stgte_swc2(13, &q_->x1); stgte_swc2(14, &q_->x2); } while (0)
#define gte_stsxy3_f3(r0)  STGTE_STSXY3_PRIM(POLY_F3, r0)
#define gte_stsxy3_f4(r0)  STGTE_STSXY3_PRIM(POLY_F4, r0)
#define gte_stsxy3_ft3(r0) STGTE_STSXY3_PRIM(POLY_FT3, r0)
#define gte_stsxy3_ft4(r0) STGTE_STSXY3_PRIM(POLY_FT4, r0)
#define gte_stsxy3_g3(r0)  STGTE_STSXY3_PRIM(POLY_G3, r0)
#define gte_stsxy3_g4(r0)  STGTE_STSXY3_PRIM(POLY_G4, r0)
#define gte_stsxy3_gt3(r0) STGTE_STSXY3_PRIM(POLY_GT3, r0)
#define gte_stsxy3_gt4(r0) STGTE_STSXY3_PRIM(POLY_GT4, r0)
#else
#define STGTE_STSXY3_OFS(r0, a, b, c) do { uint8_t *q_ = (uint8_t *)(r0); \
    stgte_swc2(12, q_ + (a)); stgte_swc2(13, q_ + (b)); stgte_swc2(14, q_ + (c)); } while (0)
#define gte_stsxy3_f3(r0)  STGTE_STSXY3_OFS(r0, 8, 12, 16)
#define gte_stsxy3_f4(r0)  STGTE_STSXY3_OFS(r0, 8, 12, 16)
#define gte_stsxy3_ft3(r0) STGTE_STSXY3_OFS(r0, 8, 16, 24)
#define gte_stsxy3_ft4(r0) STGTE_STSXY3_OFS(r0, 8, 16, 24)
#define gte_stsxy3_g3(r0)  STGTE_STSXY3_OFS(r0, 8, 16, 24)
#define gte_stsxy3_g4(r0)  STGTE_STSXY3_OFS(r0, 8, 16, 24)
#define gte_stsxy3_gt3(r0) STGTE_STSXY3_OFS(r0, 8, 20, 32)
#define gte_stsxy3_gt4(r0) STGTE_STSXY3_OFS(r0, 8, 20, 32)
#endif

#define gte_stsz(r0)   stgte_swc2(19, (void *)(r0))
#define gte_stsz3(r0, r1, r2) do { stgte_swc2(17, (void *)(r0)); stgte_swc2(18, (void *)(r1)); stgte_swc2(19, (void *)(r2)); } while (0)
#define gte_stsz4(r0, r1, r2, r3) do { stgte_swc2(16, (void *)(r0)); stgte_swc2(17, (void *)(r1)); \
    stgte_swc2(18, (void *)(r2)); stgte_swc2(19, (void *)(r3)); } while (0)
#define gte_stotz(r0)  stgte_swc2(7, (void *)(r0))
#define gte_stopz(r0)  stgte_swc2(24, (void *)(r0))
#define gte_stdp(r0)   stgte_swc2(8, (void *)(r0))
#define gte_strgb(r0)  stgte_swc2(22, (void *)(r0))
#define gte_strgb3(r0, r1, r2) do { stgte_swc2(20, (void *)(r0)); stgte_swc2(21, (void *)(r1)); stgte_swc2(22, (void *)(r2)); } while (0)
#define gte_stlvnl(r0) do { uint8_t *q_ = (uint8_t *)(r0); \
    stgte_swc2(25, q_); stgte_swc2(26, q_ + 4); stgte_swc2(27, q_ + 8); } while (0)
#define gte_stlvl(r0)  do { uint8_t *q_ = (uint8_t *)(r0); \
    stgte_swc2(9, q_); stgte_swc2(10, q_ + 4); stgte_swc2(11, q_ + 8); } while (0)
#define gte_stsv(r0)   do { void *q_ = (void *)(r0); \
    uint32_t a_ = stgte_mfc2(9), b_ = stgte_mfc2(10), c_ = stgte_mfc2(11); \
    stgte_wr16(q_, 0, a_); stgte_wr16(q_, 2, b_); stgte_wr16(q_, 4, c_); } while (0)
/* IR1..3 into one column of a MATRIX */
#define gte_stclmv(r0) do { void *q_ = (void *)(r0); \
    uint32_t a_ = stgte_mfc2(9), b_ = stgte_mfc2(10), c_ = stgte_mfc2(11); \
    stgte_wr16(q_, 0, a_); stgte_wr16(q_, 6, b_); stgte_wr16(q_, 12, c_); } while (0)
#define gte_stflg(r0)  stgte_wr32((void *)(r0), 0, stgte_cfc2(31))

#endif /* ST_INLINE_C_H */
