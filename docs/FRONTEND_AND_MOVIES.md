# Front-end programs and movies (M1)

Shadow Tower is seven PS1 programs. PSX.EXE, the boot program, loads one at a
time at 0x80011000 and, when it returns, the one whose index it left in the
mailbox's next-program byte (0x800103f0). M0 ported only ST.EXE. M1 runs the
four front-end programs too, with the movies and the CD's XA audio they need.

| Index | Program | What it does | Next |
| --- | --- | --- | --- |
| 0 | STR.EXE | first run: AGETEC.STR (START cannot skip it), the FLOGO320.TIM logo, OPEN.STR; next run: DEMO.STR with the title blended over it | TITLE |
| 1 | TITLE.EXE | the title picture and menu, TITLE.XA, the menu sounds | new game: OPTXT; continue: ST (mailbox byte 1 = 2); versus: VS; timeout (1,320 frames without a press): STR |
| 2 | OPTXT.EXE | the opening text over OPTXT.XA; START ends it | ST |
| 3 | ST.EXE | the game | TITLE after a game over, END after the ending |
| 4 | END.EXE | END.STR (24-bit), then STAFF.STR (16-bit) with the staff roll drawn over it | TITLE |
| 5 | VS.EXE | versus mode | not built yet: back to TITLE with a log line |

## Building the programs

`CMakeLists.txt` ("The front-end programs") compiles each program's units from
the decomp's `config/units.toml` (`STR.EXE`, `TITLE.EXE`, `OPTXT.EXE`,
`END.EXE`) like the FDAT overlays: every symbol a program's objects define is
renamed with the prefix `prg_<name>_` (`cmake/overlay_rename.cmake`), so their
`main`, `display`, `next_program`, `pad_data` and the rest no longer collide
with each other's or ST's. Each program is an image between two markers
(`port/platform/image_marker.c`): its `.data` is put back and its `.bss`
cleared on every run, as loading it from disc did. The `image_layout` test
checks the `prg_` globals lie inside their markers.

`game/st_programs.c` is PSX.EXE's loop. Options:

| Option | Meaning |
| --- | --- |
| `--start PROGRAM` | the first program (`str`, `title`, `optxt`, `st`, `end`); `st` is as after OPTXT.EXE (mailbox byte 1 = 1) |
| `--until-program P` | exit 0 when program P starts (the `frontend_*` tests) |
| `--skip-frontend` | M0's behaviour: STR, TITLE (as a new game), OPTXT and END are skipped, so a run with no input reaches ST (`boot_headless`) |

Without input a run never reaches ST on its own, as on the PS1: the title
times out to the attract movie and back.

END.EXE writes one PS1 address by number (`STAFF_ROLL_WORD`, 0x8002fd7c, a
word of its own `.sbss` nothing reads). The pinned decomp spells it as the
number, so `game/st_retail_page.c` maps 64 KiB of memory at 0x80020000
before END runs. A decomp change (below) spells it through `kf/lib/abi.h`'s
new `KF_FIXED_ADDRESS`, which the port's override already defines as the
variable's address; when the pin moves past it, `st_retail_page.c` goes.

SDK calls only the front-end programs make: `SetPolyF4`, `LoadImage2`,
`StoreImage2`, `ClearImage2` (`port/sdk/gpu_frontend.c`, the immediate
transfers as the queued ones), LIBETC's `PadInit`/`PadRead`/`PadStop`
(END.EXE; `port/sdk/pad_etc.c`, over LIBPAD's direct mode), and TITLE's
`SsStart`, `SsVabOpenHead`, `SsVabTransBody`, `SsUtSetVVol`
(`port/sdk/snd_frontend.c`: silent stubs owned by the sound work, to be
deleted when LIBSND has them).

LIBPAD now reports port 1's digital pad as PCSX-Redux does: disconnected until
the first exchange after `PadStartCom`, then `PadStateFindCTP1` (a pad that
takes no actuator commands), where M0 answered `PadStateStable` at once. The
front-end programs keep the state they read; ST does not.

## Movies

The two movie players (STR.EXE and END.EXE) follow Sony's sample player:
`strKickCD` starts a streamed read with `CdRead2`, `strNext` polls
`StGetNext` for a whole frame, `DecDCTvlc` turns its bitstream into run-level
data, `DecDCTin` starts the MDEC and `DecDCTout` takes one column of
macroblocks (24 halfwords by 240 lines in 24-bit, 16 in 16-bit) at a time;
the `DecDCToutCallback` callback (`strCallback`) starts the next column and
`LoadImage`s the one just done into VRAM, through the normal LIBGPU path.

### MDEC (port/mdec, port/sdk/press.c)

`port/mdec` is a model of the MDEC written from psx-spx: the run-level
decoding with its quantisation rules, the IDCT as psx-spx's `real_idct_core`
(two passes against the scale table), YUV to RGB with psx-spx's constants,
and 24-bit, 15-bit, 8-bit and 4-bit output, readable in any word counts; and
`DecDCTvlc`'s bitstream decoding for BS versions 1, 2 and 3. Its README lists
where psx-spx leaves the hardware's exact rounding open and what was chosen.
`st_mdec_test` checks the tables, the IDCT against a double-precision
reference (all within 1), the colour conversion, run-level decoding, the VLC
codes (every AC code, escapes, v3's DC) and reads in odd sizes.

LIBPRESS (`press.c`): `DecDCTin` writes the depth (mode bit 0: 24-bit, else
15-bit) and the STP bit (mode bit 1) into the run-level command word as
LIBPRESS does. `DecDCTout` decodes in the call. On the PS1 the transfer runs
while the game goes on and its end raises the callback; here a transfer the
callback starts is decoded at once and its callback runs after the current
one returns, never nested, so the two column buffers alternate as on the PS1.

### Streaming (port/sdk/cd.c, port/sdk/cd_stream.c)

`CdRead2(CdlModeStream | ...)` starts a real-time read. Each data sector's
`StHEADER` (frame number, sector number and count, size) places its 2016 data
bytes in its frame's slot of the game's ring (`StSetRing`'s buffer); a frame
whose sectors have all come is handed out by `StGetNext` (data and header,
whose `frameCount` the players increment) and freed by `StFreeRing`. A frame
that cannot get room, or whose sectors stop coming, is lost, as on the PS1.

Playback speed: the players are paced by the stream, not by a clock of their
own. A real-time read (`CdlModeRT`: movies, XA music and voices) delivers 150
sectors a second at double speed (75 at single), counted per vblank at the
NTSC rate (60000/1001 Hz) without drift; other reads keep M0's 8 sectors a
vblank, so loads stay fast. Time passes only in VSync here, so a `StGetNext`
that finds no frame while the drive is still streaming lets one vblank pass
(as `KF_BUSY_WAIT` does); after 600 such vblanks without a frame it stops
waiting and the players' own poll count runs out, as their 0x800000 polls do
on the PS1. Measured: AGETEC.STR 103 frames in 314 vblanks (6 sectors a
frame), OPEN.STR 2,089 frames in 4,184 vblanks (5 sectors: 30 frames a
second), DEMO.STR 2,159 frames in 6,475, END.STR 2,465 in 4,929, STAFF.STR
1,619 in 3,243; no frame lost.

### XA audio (port/movie)

In a real-time read the drive sends XA audio sectors to the sound hardware,
not to the game: `cd.c` gives them to `port_xa_sector`, only the
`CdlSetfilter` file and channel when `CdlModeSF` is set (TITLE.XA, OPTXT.XA),
every one otherwise (the movies' interleaved sound). `xa_adpcm.c` decodes them
per psx-spx (4- and 8-bit, mono and stereo, 37.8 and 18.9 kHz, the four
filters, per-channel history across sectors); `st_xa_test` checks values
worked by hand. `xa_out.c` pushes each sector's frames to an audio stream of
its rate and channel count (`audio_stream_open`/`audio_stream_push`, the
contract with port/audio, which resamples and mixes it with the SPU). Until
the sound branch lands, port/audio is a no-op stub (`/* STUB: owned by B */`).
The SPU's CD input volume (`SsSetSerialVol`, `SsSetSerialAttr`) is LIBSND's:
it is not applied to the XA stream here. `ST_DUMP_XA=<file>` appends the
decoded audio to a raw 16-bit stereo 37,800 Hz file, to check it without
playing it. ST.EXE's own XA (music and voices, `src/game/sound/xa.c`) goes
the same way.

## Comparison with the retail game

`tools/state-compare` covers the front-end programs (its README, "Front-end
programs"): their frames' globals, and the movies' MDEC output transfer by
transfer. Results are in the pull request that added this.

## Decomp-side change (not pushed)

`port/m1-frontend` in the decomp (local, from 8e969514): `KF_FIXED_ADDRESS`
in `include/kf/lib/abi.h`, used by END.EXE's `STAFF_ROLL_WORD`; the retail
build is byte-identical.
