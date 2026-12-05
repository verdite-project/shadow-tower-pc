# Building

The port compiles the decomp's C (the `decomp` submodule) as a native 64-bit
program. It needs your own copy of the game disc to run; nothing from the
disc is built in.

## Requirements

- CMake 3.21 or later and Ninja.
- clang (Windows: an llvm-mingw toolchain, which brings `llvm-nm` and
  `llvm-objcopy`; Linux: clang or gcc with `nm`/`objcopy` or their LLVM
  versions).
- git, for the submodule.

## Steps

```sh
git clone --recurse-submodules https://github.com/verdite-project/shadow-tower-pc
cd shadow-tower-pc
cmake --preset windows-clang        # or linux-clang, linux-gcc
cmake --build out/windows-clang
```

The program is `out/<preset>/shadowtower(.exe)`.

The build compiles the decomp submodule as it is, at its pinned commit; the
port never edits it and carries no patches to it. A change the port needs in
the decomp source (one that keeps the retail build byte-identical) is made in
shadow-tower-decomp first, then the submodule is moved to it. After moving it,
rerun `tools/state-compare/gen_watch.py` (`tools/state-compare/README.md`).

## Running

```sh
out/windows-clang/shadowtower --disc "Shadow Tower (USA).cue" --frames 300 --max-vblanks 20000
```

| Option | Meaning |
| --- | --- |
| `--disc PATH` | the disc image: `.cue` (with its 2352-byte `.bin`), `.bin` or a 2048-byte `.iso`. Or set `ST_DISC` |
| `--frames N` | exit 0 after N main-loop frames (the area's frame hook) |
| `--max-vblanks N` | exit 2 if N simulated vertical blanks pass first |
| `-v` | log each SDK stub's first call; `-v -v` also logs every CD command |
| `--no-audio` | no audio device (also implied by `--headless` and `ST_NO_AUDIO=1`); tests use it |
| `--dump-audio FILE` | write the sound as a 44,100 Hz stereo WAV, in step with the game's vblanks (docs/AUDIO.md) |
| `--spu-trace FILE` | write the SPU event trace (docs/AUDIO.md) |
| `--rand-seed N` | the BIOS `rand()` seed at start (default 1, Sony's BIOS; OpenBIOS, the comparison's reference BIOS, starts at 0) |

The comparison with the retail game in PCSX-Redux (`tools/state-compare/README.md`) is test-only. It
is compiled only with `-DST_STATE_COMPARE=ON`, which the `windows-clang-compare` and
`linux-clang-compare` presets set (output in `out/<preset>-compare`). That build compiles ST.EXE's
units with `-finstrument-functions` (the timing replay counts the main loop's stages) and adds the
input replay, the state capture and the timing replay. A normal build has none of them: no
`-finstrument-functions`, no `__cyg_profile_*` symbols, and the options below are rejected. They are:

| Option | Meaning |
| --- | --- |
| `--input FILE` | press pad 1's buttons from a PCSX-Redux schedule (`<frame> press <BUTTON> <frames>` lines) |
| `--input-sync F`, `--input-delay D` | the schedule frame of the first main-loop frame; a shift in vblanks |
| `--state-out FILE` | write each main-loop frame's state hashes (one per watched entity) |
| `--state-full A:B` | also write every watched value of frames A..B to `FILE.full` |
| `--timing FILE` | replay the PS1's timing from a PCSX-Redux trace (`timing.txt`) |
| `--timing-log` | log each replayed timing event (twice: also each main-loop stage) |

M0 is headless and silent: no window and no audio. At exit the program
prints the SDK stubs the run called, with counts. A crash prints the
exception, the program offset and a backtrace; `tools/symbolize.sh <program>
<offset>...` names the offsets.

## Tests

```sh
cmake -B out/windows-clang -DST_TEST_DISC="path/to/Shadow Tower (USA).cue"
ctest --test-dir out/windows-clang --output-on-failure
```

- `image_layout`: every overlay's renamed globals lie between its image
  markers, so resetting an overlay covers all of its data.
- `st_duplicates`: ST.EXE's objects define no global twice except the two
  retail merged as COMMON symbols.
- `boot_headless` (with `ST_TEST_DISC`): boots and runs 300 main-loop frames.
  On Linux under WSL give it a copy of the disc on the Linux filesystem.
- `st_gte_test_gte`, `st_gte_test_libgte`: the C GTE's and LIBGTE's unit tests
  (`port/gte/tests`).
- `st_gte_test_libgte_retail`: LIBGTE's generated lookup tables against your
  own `ST.EXE`/`VS.EXE`, when `ST_RETAIL_EXE`/`ST_RETAIL_VS_EXE` are set in the
  environment; it passes without checking otherwise.

The GTE's differential harnesses (against verditeST's `Gte.cs` and the retail
LIBGTE code) are not part of the build: see `tools/gte-verify/README.md`.
