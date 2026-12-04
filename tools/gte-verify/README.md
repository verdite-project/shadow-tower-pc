# GTE verification harnesses

Two differential tests for `port/gte`, run by hand (they are not part of the
build or of `ctest`). Each builds the C code as a shared library, calls it
through P/Invoke from a .NET program, and compares it with a reference on
random inputs, register for register and byte for byte.

| Harness | C side | Reference |
| --- | --- | --- |
| `gte-vs-gtecs` | `gte.c`: every COP2 command and the register moves | verditeST's `Gte.cs` (RecompOne's GTE) |
| `libgte-vs-retail` | `libgte.c`, `rcpoly.c`: the LIBGTE functions | the retail LIBGTE routines in ST.EXE/VS.EXE, run by a small R3000 interpreter (`Mips.cs`) with `Gte.cs` as COP2 |

## What they prove

- `gte-vs-gtecs` runs 331 command variants: every opcode with each `sf`/`lm`
  combination, and every MVMVA `mx`/`v`/`cv`. Each variant gets N random
  states from each of three distributions: fully random words, game-like
  values, and edge-heavy values (min/max/zero mixes that drive saturation).
  After each command all 64 GTE registers are compared. Register moves (one
  `mtc2`/`ctc2` and read back everything) are checked as well.
- `libgte-vs-retail` calls each LIBGTE function the game links, plus the
  aliasing cases (`MulMatrix(m, m)`, `CompMatrix` with `m2 == m0`, ...) and
  RCpolyFT3/GT3/FT4/GT4 at ndiv 1-5. It compares the return value, every byte
  of a 512-byte (RCpoly: 68 KB) argument arena, and all 64 GTE registers. It
  also checks the generated lookup-table block against ST.EXE's copy at
  0x80081710.

They do not prove anything about real hardware: both compare against
`Gte.cs`. See `port/gte/README.md` for the overflow-corner choices.

## Running

Needs clang (or `CC=gcc`), the .NET 10 SDK, a checkout of
[verditeST](https://github.com/Voicedrew11/verditeST) (tested at 1d2185c) and,
for `libgte`, your own copies of `ST.EXE` and `VS.EXE` from the disc. Tested in
Git Bash on Windows; `run.sh` also builds `.so` libraries for Linux, but that
path has not been run yet.

```sh
# the GTE commands, hardware MAC model, then Gte.cs's model
tools/gte-verify/run.sh gtecs  path/to/verditeST 100000
tools/gte-verify/run.sh gtecs  path/to/verditeST 100000 compat
# LIBGTE vs the retail routines
tools/gte-verify/run.sh libgte path/to/verditeST path/to/ST.EXE path/to/VS.EXE
```

`libgte` takes optional extra arguments: vectors per function (default
100000), vectors per RCpoly at ndiv 1-3 (default 12000; ndiv 4-5 get 1/50 of
that), and a name prefix to run only some functions (`RCpoly`, `ratan2`).
Output goes to `tools/gte-verify/out/` (or `$GTE_VERIFY_OUT`). The 100000
runs take a few minutes each.

## Expected results

`gte-vs-gtecs`, N = 100000 (the `SUMMARY` lines):

| Build | random | game-like | edge-heavy |
| --- | --- | --- | --- |
| hardware model (default) | 26,699,305 / 26,700,000 | **26,700,000 / 26,700,000** | 23,421,879 / 26,700,000 |
| `compat` | 26,700,000 / 26,700,000 | 26,700,000 / 26,700,000 | 26,700,000 / 26,700,000 |

These are the 267 variants other than MVMVA `mx=3`, plus register moves
100,000/100,000. `mx=3` is reported apart and is expected to disagree: there
`Gte.cs` uses RT, while `port/gte` uses the hardware's documented "garbage"
matrix.

The default build disagrees only in the MAC1-3 overflow model.
- `port/gte` checks and wraps each partial sum to 44 bits, as hardware-validated
  emulators do. `Gte.cs` checks only the final sum.
- `STGTE_COMPAT_FINAL_SUM` (test-only, `compat` above) switches `port/gte` to
  `Gte.cs`'s model. With it, all 80.1M vectors agree, which shows that the
  overflow model is the only difference. Add `fast` after `compat` to run
  `Gte.cs` with its fast lighting path on; the result is the same.
- The harness exits non-zero if a game-like vector or a register move
  disagrees, and in `compat` mode if any vector outside `mx=3` does.

`libgte-vs-retail`: **2,783,886 / 2,783,886 agree** (`TOTAL` line), table block 0
differences.
- That is 100,000 per function, 25,000 per aliasing case, 12,000 per RCpoly at
  ndiv 1-3, and 240 per RCpoly at ndiv 4-5.
- `ratan2` reports 74 vectors as "retail traps excluded": retail divides by
  zero on them, and `port/gte` returns 0 there.
- The C side is built with `STGTE_COMPAT_FINAL_SUM`, because the retail code
  runs on `Gte.cs`.

## Licensing and what is not here

- `Gte.cs` is not copied into this repository. The projects compile it from
  the verditeST checkout you pass in (`-p:VerditeST=...`, which `run.sh`
  sets). verditeST is MIT-licensed (Copyright (c) 2026 Andrew).
- `common/GteCsStubs.cs` is written for this harness. It holds empty stand-ins
  for the RecompOne runtime hooks that `Gte.cs` calls.
- The rest (`Program.cs`, `Mips.cs`, `shim.c`) is this project's code. No
  emulator code was copied.
- No game bytes are committed. The harness reads the EXEs from the paths you
  give it at run time. Function addresses are the only retail facts in the
  code.
