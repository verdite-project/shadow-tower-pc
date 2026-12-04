/*
 * gte_stdint.h - the fixed-width types of the GTE's headers (gte.h, libgte.h,
 * inline_c.h).
 *
 * Game code includes those headers (through INLINE_C.H, GTEMAC.H, LIBGTE.H)
 * and must not see a host header: the port compiles it with `long` defined as
 * int on LP64 hosts, which a C library's <stdint.h> does not survive. There
 * (STGTE_NO_HOST_HEADERS, or `long` defined as a macro) the types come from
 * the compiler's predefined macros, which name no `long` for these widths;
 * host code (gte.c, libgte.c, the tests) gets <stdint.h>. For the same
 * reason they include no <stddef.h> (the compiler's own names size_t as
 * `long unsigned int` there).
 */
#ifndef ST_GTE_STDINT_H
#define ST_GTE_STDINT_H

#if defined(STGTE_NO_HOST_HEADERS) || defined(long)
typedef __INT8_TYPE__ int8_t;
typedef __INT16_TYPE__ int16_t;
typedef __INT32_TYPE__ int32_t;
typedef __UINT8_TYPE__ uint8_t;
typedef __UINT16_TYPE__ uint16_t;
typedef __UINT32_TYPE__ uint32_t;
/* __INT64_TYPE__ is `long int` on LP64 hosts */
typedef int int64_t __attribute__((mode(DI)));
typedef unsigned int uint64_t __attribute__((mode(DI)));
#else
#include <stdint.h>
#endif

#endif /* ST_GTE_STDINT_H */
