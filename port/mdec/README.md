# port/mdec - PS1 MDEC and BS (DecDCTvlc) decoder

C99, no dependencies. `mdec.h` includes no system header (safe for game code
built without host headers, and with `-Dlong=int`). Written from psx-spx only:

- *Macroblock Decoder (MDEC)*: MDEC Commands, MDEC Decompression
  (`rl_decode_block`, `real_idct_core`, `yuv_to_rgb`, `y_to_mono`), MDEC Data Format.
- *CDROM File Formats*: BS Compression Headers (v1/v2/v3), DC Values (v1/v2, v3),
  AC Values (Huffman codes for BS v1/v2/v3/iki), BS Files (bit order), BS fraquant
  (the name/endpoints of LIBPRESS's default quant table).

## API (mdec.h)

| call | does |
|---|---|
| `mdec_init` | zero the state |
| `mdec_set_quant(s, luma64, chroma64)` | MDEC(2) tables, zigzag order (`chroma64` may be 0) |
| `mdec_set_scale(s, scale64)` | MDEC(3) table |
| `mdec_load_default_tables` | what DecDCTReset uploads (default quant for both, standard scale) |
| `mdec_begin(s, cmd)` | start MDEC(1) (decode; `cmd` must stay valid), or apply MDEC(2)/(3) from `cmd[1..]` |
| `mdec_read(s, out, words)` | DMA1 output in any word counts; returns words written (short = input ran out) |
| `mdec_done(s)` | no more output possible |
| `mdec_vlc(bs, out, max)` / `mdec_vlc_n(bs, bs_words, out, max)` | DecDCTvlc, BS v1/v2/v3; 0 = ok, else `MDEC_VLC_ERR_*` |
| `mdec_idct`, `mdec_yuv_to_rgb24`, `mdec_rgb24_to_15`, `mdec_y_to_mono` | building blocks (tests) |

Output: 24-bit = R,G,B bytes, 16x16 raster, 192 words/macroblock; 15-bit = BGR555 +
STP bit 15, 128 words; 8-bit mono 16 words/block; 4-bit mono 8 words (first pixel
in the low nibble). `mdec_vlc` writes out[0] = first BS header word (3800xxxxh,
the MDEC(1) command: 15-bit unsigned, xxxx = word count), then the halfwords,
FE00h-padded to xxxx words.

## Tests (tests/test_mdec.c, `st_mdec_test`)

Default tables vs psx-spx; IDCT DC-only flat values (hand-computed) and all 64
single-coefficient positions x 8 amplitudes vs a double-precision IDCT (all within
+-1; 2606 of 32768 samples differ by exactly 1); RL 11-bit saturation and the
y_to_mono 9-bit wrap; YUV->RGB hand values (24/15-bit, signed/unsigned, clamping)
and a sweep vs the float formula; a hand-made RL stream (padding, q=0, saturation,
negative rounding, full block without EOB) vs hand-dequantised blocks; VLC with a
string-table encoder: every AC code both signs, escapes (incl. v1 level-0), v2/v3
DC (every v3 size category, luma and chroma), errors; BS->RL->pixels roundtrip vs
a float reference (worst 2); 7-word reads == one big read.

## Ambiguities and choices

1. **Division rounding.** psx-spx writes `/8`, `/2000h`. We use floor (arithmetic
   shift) everywhere: dequant `(l*qt*q+4)>>3`, IDCT `(sum+0FFFh)>>13`.
   `-DMDEC_ROUND_TRUNCATE` switches dequant/IDCT to C truncation. The scale table
   always uses `>>3` ("only the upper 13bit").
2. **IDCT exactness.** psx-spx itself says real_idct_core is "roughly like" the
   hardware ("results aren't perfect"). Followed literally; no inter-pass saturation.
3. **YUV->RGB fixed point** is unknown per psx-spx. We use its constants in 16.16
   and round each chroma term to nearest (ties up); no 9-bit limit on colour.
4. **15-bit rounding** is undocumented: upper 5 bits of each 8-bit output byte.
5. **Fully defined blocks.** After k=63 the block ends without reading another
   halfword (psx-spx text: EOB not required); a following FE00h is padding.
6. **q=0** stores level*2 without zigzag for all entries, DC included (psx-spx).
7. **Truncated input** inside a block ends the block; a macroblock missing blocks
   is dropped (hardware would wait for more data).
8. **Default quant table**: psx-spx gives only `02h,10h,10h,13h,..,53h`; the rest is
   the MPEG-1 intra matrix in zigzag order (which those endpoints match), DC=2.
9. **DecDCTvlc padding / size**: psx-spx doesn't describe LIBPRESS's output beyond
   the header; we pad with FE00h to the header word count and report data that
   exceeds it (`MDEC_VLC_ERR_SIZE`). v3 DC uses the "newer" 10-bit wrap formula
   (identical to the older one for in-range DCs).
