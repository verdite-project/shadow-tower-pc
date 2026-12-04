/*
 * gtemac.h - the GTEMAC.H compound macros Shadow Tower uses, built from the
 * inline_c.h primitives exactly as the original header composes them.
 */
#ifndef ST_GTEMAC_H
#define ST_GTEMAC_H

#include "inline_c.h"

/* r3 = r1 * r2 (rotation parts only), column by column through RT*IR. */
#define gte_MulMatrix0(r1, r2, r3) do { \
    gte_SetRotMatrix(r1); \
    gte_ldclmv(r2); gte_rtir(); gte_stclmv(r3); \
    gte_ldclmv((char *)(r2) + 2); gte_rtir(); gte_stclmv((char *)(r3) + 2); \
    gte_ldclmv((char *)(r2) + 4); gte_rtir(); gte_stclmv((char *)(r3) + 4); \
} while (0)

/* r2 = RT * r1 + TR (VECTOR), r3 = FLAG */
#define gte_RotTrans(r1, r2, r3) do { \
    gte_ldv0(r1); gte_rt(); gte_stlvnl(r2); gte_stflg(r3); \
} while (0)

#endif /* ST_GTEMAC_H */
