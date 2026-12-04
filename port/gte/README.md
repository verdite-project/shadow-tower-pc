# port/gte — the PS1 GTE in C

The geometry coprocessor (COP2) and the GTE side of Sony's SDK as plain C11, for the native build of the decomp. Nothing here emulates the CPU: the decomp's DMPSX macros and LIBGTE calls become C calls on one global GTE state (`stgte`).

| File | What |
|---|---|
| `gte.h`, `gte.c` | GTE state, register moves (`stgte_mtc2/mfc2/ctc2/cfc2/lwc2/swc2`), every COP2 command (`stgte_command`), the UNR divider |
| `inline_c.h` | DMPSX `INLINE_C.H` replacement: same macro names and arguments |
| `gtemac.h` | the `GTEMAC.H` compound macros the game uses (`gte_MulMatrix0`, `gte_RotTrans`) |
| `libgte.h`, `libgte.c` | LIBGTE types (PS1 layout, fixed-width) and the 27 library functions ST.EXE/VS.EXE link |
| `rcpoly.c`, `rcpoly_prims.h` | `RCpolyFT3/FT4/GT3/GT4` recursive subdivision |
| `sdk/` | `INLINE_C.H`, `GTEMAC.H`, `LIBGTE.H` case shims for the decomp's `#include <...H>` |
| `gte_stdint.h` | the fixed-width types of the headers: the compiler's own for game code (`STGTE_NO_HOST_HEADERS`), `<stdint.h>` otherwise |
| `tests/` | unit tests (no retail data needed) and the table check against a retail EXE |

## Use

```cmake
add_subdirectory(port/gte)            # target st_gte, includes port/gte and port/gte/sdk
target_link_libraries(game PRIVATE st_gte)
```

Set `ST_GTE_LIBGPU_INCLUDE_DIR` to the directory with the port's `LIBGPU.H`: `rcpoly.c` is then compiled with `STGTE_HAVE_LIBGPU` and writes `POLY_*` members by name (so a wider `tag` works). Code that includes `inline_c.h` defines `STGTE_HAVE_LIBGPU` itself to get the same for the `gte_stsxy3_*` packet stores (the port compiles all game code with it). Without it both use the PS1 primitive layout (4-byte tag). Only `rcpoly.c` sees that directory: an SDK include directory would shadow the host's headers in host code (`MALLOC.H` for `malloc.h` on Windows).

The port compiles game code with `long` defined as `int` on Linux, so the headers game code includes (`gte.h`, `libgte.h`, `inline_c.h`) include no host header: with `STGTE_NO_HOST_HEADERS` (or `long` defined as a macro), `gte_stdint.h` takes the fixed-width types from the compiler. LIBGTE's `long` is `stgte_long`: `long` where the host's `long` is 32 bits (Windows), so the decomp's `long *` arguments match the `VECTOR`/`MATRIX` fields, `int32_t` elsewhere.

RCpoly links primitives into the ordering table through `stgte_prim_addr` (default: pointer & 0xFFFFFF). The port's `ResetGraph` (`port/sdk/gpu.c`) sets it to the 24-bit link `setaddr` stores.

Tests: `ctest` in the build directory (the top-level build registers them). Differential harnesses against verditeST's `Gte.cs` and the retail LIBGTE code: `tools/gte-verify/`. `st_gte_test_libgte_retail` checks the generated tables byte for byte against `ST_RETAIL_EXE` / `ST_RETAIL_VS_EXE` and skips if they are unset.

## Semantics and sources

Written from the public hardware documentation (psx-spx, "Geometry Transformation Engine"), the retail MIPS code of the LIBGTE routines, and verditeST's MIT-licensed `Gte.cs` (RecompOne) as a cross-check. No GPL emulator code was used.

Bit-exact behaviour that is modelled:

- MAC1..3 are 44-bit accumulators: each partial sum (translation, then each product, in hardware order) is checked for overflow (FLAG 30..25) and wrapped to 44 bits; MAC0 is checked against 32 bits; IR saturation with and without `lm`; colour FIFO saturation; SZ3/OTZ 0..FFFF; SX2/SY2 −400h..3FFh; IR0 0..1000h.
- RTPS/RTPT: the UNR reciprocal table + Newton step divide, `H >= 2*SZ3` overflow (FLAG 17, result 1FFFFh); the IR3 quirk (FLAG 22 judged on MAC3>>12 as if lm=0, value clamped per lm); depth cue only on the last RTPT vertex.
- Depth-cue interpolation: the `(FC<<12) − MAC` step saturates as if lm=0.
- MVMVA: all matrix/vector/translation selections, including the cv=2 (FC) bug and the mx=3 "garbage" matrix.
- Register quirks: H reads back sign-extended, IRGB/ORGB, LZCS/LZCR, SXYP push, FLAG write mask and bit 31 summary (bits 30..23, 18..13).
- LIBGTE: literal translations of the retail routines, including every GTE side effect (`MulMatrix` leaves RT/V0/MAC/IR changed, `MatrixNormal` round-trips RT, etc.). Lookup tables are generated from formulas at first use, never copied (the 12-entry `catan` table needs 3 explicit corrections; every other table is reproduced exactly).

Known divergences from the retail code, all outside what the game can reach: `ratan2` returns 0 where retail traps (divide by zero for (0, INT32_MIN) and (INT32_MIN, 0)); `RCpoly*` stop at `cr[4]` instead of running off the array for ndiv 0 or >5 and do not fill the `rtn` slots; `gteMIMefunc` does nothing for n <= 0; `SquareRoot0` of a negative number reproduces ST.EXE's out-of-table read, not VS.EXE's.

`STGTE_COMPAT_FINAL_SUM` (tests only) switches the MAC1..3 overflow model to "check the final sum only, never wrap", which is what `Gte.cs` does; with it the two implementations agree everywhere except mx=3.

## Hooks for later

`stgte_project_hook` (gte.h) is called after each RTPS/RTPT vertex with the untruncated 44-bit view-space position, outside the bit-exact path; a higher-precision renderer can collect vertices there. `stgte_divide` exposes the GTE's divide.
