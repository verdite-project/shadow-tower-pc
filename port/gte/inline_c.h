/* STUB: replaced by m0/gte */
/*
 * Every DMPSX GTE macro the game uses, as a no-op: enough to compile and link.
 * The stores (gte_st*) write zeros, so what the game reads back is the same
 * from run to run rather than whatever its stack held. The real ones run the
 * C GTE (port/gte/gte.c, branch m0/gte).
 */
#ifndef PORT_GTE_INLINE_C_H
#define PORT_GTE_INLINE_C_H

#define PORT_GTE_NOP(...) ((void)0)
#define PORT_GTE_ZERO(p, bytes) __builtin_memset((void *)(p), 0, (bytes))

#define gte_MulMatrix0 PORT_GTE_NOP
#define gte_RotTrans PORT_GTE_NOP
#define gte_SetBackColor PORT_GTE_NOP
#define gte_SetColorMatrix PORT_GTE_NOP
#define gte_SetFarColor PORT_GTE_NOP
#define gte_SetGeomOffset PORT_GTE_NOP
#define gte_SetGeomScreen PORT_GTE_NOP
#define gte_SetLightMatrix PORT_GTE_NOP
#define gte_SetRotMatrix PORT_GTE_NOP
#define gte_SetTransMatrix PORT_GTE_NOP
#define gte_SetTransVector PORT_GTE_NOP
#define gte_dpcs PORT_GTE_NOP
#define gte_ldclmv PORT_GTE_NOP
#define gte_lddp PORT_GTE_NOP
#define gte_ldlvl PORT_GTE_NOP
#define gte_ldopv1 PORT_GTE_NOP
#define gte_ldopv2 PORT_GTE_NOP
#define gte_ldrgb PORT_GTE_NOP
#define gte_ldsxy0 PORT_GTE_NOP
#define gte_ldsxy3 PORT_GTE_NOP
#define gte_ldv0 PORT_GTE_NOP
#define gte_ldv3 PORT_GTE_NOP
#define gte_ldv3c PORT_GTE_NOP
#define gte_nccs PORT_GTE_NOP
#define gte_nccs_b PORT_GTE_NOP
#define gte_ncct PORT_GTE_NOP
#define gte_ncct_b PORT_GTE_NOP
#define gte_ncds PORT_GTE_NOP
#define gte_ncds_b PORT_GTE_NOP
#define gte_ncdt PORT_GTE_NOP
#define gte_ncdt_b PORT_GTE_NOP
#define gte_nclip PORT_GTE_NOP
#define gte_op12 PORT_GTE_NOP
#define gte_rt PORT_GTE_NOP
#define gte_rtir PORT_GTE_NOP
#define gte_rtps PORT_GTE_NOP
#define gte_rtpt PORT_GTE_NOP
#define gte_rtv0 PORT_GTE_NOP
#define gte_rtv0tr PORT_GTE_NOP
#define gte_sqr0 PORT_GTE_NOP
#define gte_stclmv(r) (PORT_GTE_ZERO((char *)(r) + 0, 2), PORT_GTE_ZERO((char *)(r) + 6, 2), PORT_GTE_ZERO((char *)(r) + 12, 2))
#define gte_stflg(r) PORT_GTE_ZERO(r, 4)
#define gte_stlvnl(r) PORT_GTE_ZERO(r, 12)
#define gte_stopz(r) PORT_GTE_ZERO(r, 4)
#define gte_strgb(r) PORT_GTE_ZERO(r, 4)
#define gte_strgb3(r0, r1, r2) (PORT_GTE_ZERO(r0, 4), PORT_GTE_ZERO(r1, 4), PORT_GTE_ZERO(r2, 4))
#define gte_stsv(r) PORT_GTE_ZERO(r, 6)
#define gte_stsxy(r) PORT_GTE_ZERO(r, 4)
#define gte_stsxy0(r) PORT_GTE_ZERO(r, 4)
#define gte_stsxy3(r0, r1, r2) (PORT_GTE_ZERO(r0, 4), PORT_GTE_ZERO(r1, 4), PORT_GTE_ZERO(r2, 4))
#define gte_stsxy3_ft3 PORT_GTE_NOP
#define gte_stsxy3_ft4 PORT_GTE_NOP
#define gte_stsxy3_gt3 PORT_GTE_NOP
#define gte_stsxy3_gt4 PORT_GTE_NOP
#define gte_stsz(r) PORT_GTE_ZERO(r, 4)
#define gte_stsz3(r0, r1, r2) (PORT_GTE_ZERO(r0, 4), PORT_GTE_ZERO(r1, 4), PORT_GTE_ZERO(r2, 4))

#endif
