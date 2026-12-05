#!/usr/bin/env python3
"""Compares the front-end programs' captures and the movies' MDEC output of a PCSX-Redux run
and a port run (README.md, "Front-end programs").

usage: frontend_compare.py <retail run dir> <port run dir>

- fe_<run>_<program>.txt: per front-end run, the frames' group hashes (F) and watched words (V);
  prints, per run, how many frames match, the first differing frame, its groups and words.
- movie.txt / movie.bin: one line per MDEC transfer (a column of macroblocks) and the first
  transfers' pixels; prints how many match and, for the kept pixels, how the differing bytes
  differ (count, largest difference, a histogram).
- vram/fe_<run>_<program>_NNNNNN.bin (ST_FE_VRAM_EVERY, both sides): the whole VRAM at a front-end
  frame. Per run: the pixels that differ in the draw buffers (by class, as tools/frame-compare
  puts them) and in the rest of VRAM (textures, CLUTs, what the programs left there). TITLE and
  OPTXT draw no movie: the rest must be identical, and a dump may hold at most FAR_LIMIT
  draw-buffer pixels more than 3 steps off in a channel. Dithering is off by 1; a large scaled
  FT4 picks a neighbouring texel in a column here and there (OPTXT's text 4 pixels a dump, the
  USE ITEM title 20); a texture drawn from the wrong VRAM is hundreds (TITLE's PUSH START margin
  2,388, one 24x24 item icon 1,136). With ST_GPU_REDUX=1 on the port TITLE's dumps are identical.
  STR's and END's are reported only (MDEC output).
- vram/at_NNNNNN.bin (ST_VRAM_FRAMES, both sides): the whole VRAM at a schedule frame, checked as
  TITLE's (s_items: 4190,4200, the USE ITEM page, whose row icons are drawn from VRAM positions
  in the menu scratch).
Exit code 0 when everything compared matches.
"""
import re
import sys
from collections import Counter
from pathlib import Path


def read_fe(path):
    groups, frames, values = [], [], {}
    for line in open(path):
        if line.startswith("# groups"):
            groups = [g.split(":")[0] for g in line.split()[2:]]
        elif line.startswith("F "):
            f = line.split()
            frames.append((int(f[1]), int(f[2]), f[3:]))
        elif line.startswith("V "):
            f = line.split()
            values[int(f[1])] = f[2:]
    return groups, frames, values


def compare_fe(r, p):
    ok = True
    runs = sorted(r.glob("fe_*.txt"), key=lambda q: int(q.stem.split("_")[1]))
    if not runs:
        print("front-end: the retail run has no front-end captures")
    for rf in runs:
        pf = p / rf.name
        if not pf.exists():
            print(f"{rf.stem}: no port capture")
            ok = False
            continue
        gr, fr, vr = read_fe(rf)
        gp, fp, vp = read_fe(pf)
        n = min(len(fr), len(fp))
        first = next((i for i in range(n) if fr[i][2] != fp[i][2]), None)
        timing = sum(1 for i in range(n) if fr[i][1] != fp[i][1])
        lens = f"retail {len(fr)}, port {len(fp)} frames"
        if first is None:
            print(f"{rf.stem}: MATCH {n} frames ({lens}; vblank column differs in {timing})")
            if len(fr) != len(fp):
                ok = False
            continue
        ok = False
        same = sum(1 for i in range(n) if fr[i][2] == fp[i][2])
        diff_groups = [gr[k] for k, (a, b) in enumerate(zip(fr[first][2], fp[first][2])) if a != b]
        print(f"{rf.stem}: first difference at frame {first} ({lens}; {same} of {n} frames identical): "
              f"{', '.join(diff_groups)}")
        if first in vr and first in vp:
            words = [(k, a, b) for k, (a, b) in enumerate(zip(vr[first], vp[first])) if a != b]
            print("  words (index retail port): " + "  ".join(f"{k} {a} {b}" for k, a, b in words[:12]))
    return ok


def compare_movie(r, p):
    rt, pt = r / "movie.txt", p / "movie.txt"
    if not rt.exists():
        print("movie: the retail run decoded no movie")
        return True
    if not pt.exists():
        print("movie: the port decoded no movie")
        return False
    dr = [l.split() for l in open(rt) if l.startswith("D ")]
    dp = [l.split() for l in open(pt) if l.startswith("D ")]
    n = min(len(dr), len(dp))
    same = sum(1 for i in range(n) if dr[i][2:] == dp[i][2:])
    print(f"movie: {same} of {n} MDEC transfers identical (retail {len(dr)}, port {len(dp)})")
    if same == n:
        return len(dr) == len(dp)
    br, bp = (r / "movie.bin").read_bytes(), (p / "movie.bin").read_bytes()
    hist, bytes_diff, total, slices_diff = Counter(), 0, 0, 0
    off = 0
    for i in range(n):
        size = int(dr[i][2]) * 4
        if off + size > min(len(br), len(bp)):
            break
        a, b = br[off:off + size], bp[off:off + size]
        if a != b:
            slices_diff += 1
            for x, y in zip(a, b):
                if x != y:
                    bytes_diff += 1
                    hist[abs(x - y)] += 1
        total += size
        off += size
    if total:
        print(f"  kept pixels: {slices_diff} transfers differ; {bytes_diff} of {total} bytes "
              f"({100.0 * bytes_diff / total:.3f}%); |difference| histogram {dict(sorted(hist.items()))}")
    return False


VRAM_W, VRAM_H = 1024, 512
# the draw buffers: x 0..319 (STR and END: the 480 halfwords of a 24-bit row), y 0..479
FB_WIDTH = {"str": 480, "end": 480}
CHECKED = ("title", "optxt", "at")
FAR_LIMIT = 64


def pixel_class(a, b):
    if (a ^ b) == 0x8000:
        return "mask"
    d = max(abs(((a >> s) & 31) - ((b >> s) & 31)) for s in (0, 5, 10))
    return "off-by-1" if d <= 1 else "near" if d <= 3 else "far"


def compare_vram_pair(rf, pf, fbw):
    """(draw-buffer classes, rest-of-VRAM count, rest bounding box) of one pair of dumps"""
    row = VRAM_W * 2
    a, b = rf.read_bytes()[: row * VRAM_H], pf.read_bytes()[: row * VRAM_H]
    fb, rest, box = Counter(), 0, None
    for y in range(VRAM_H):
        ra, rb = a[y * row:(y + 1) * row], b[y * row:(y + 1) * row]
        if ra == rb:
            continue
        for x in range(VRAM_W):
            pa = ra[2 * x] | ra[2 * x + 1] << 8
            pb = rb[2 * x] | rb[2 * x + 1] << 8
            if pa == pb:
                continue
            if x < fbw and y < 480:
                fb[pixel_class(pa, pb)] += 1
            else:
                rest += 1
                box = (x, y, x, y) if box is None else (
                    min(box[0], x), min(box[1], y), max(box[2], x), max(box[3], y))
    return fb, rest, box


def compare_fe_vram(r, p):
    ok = True
    runs = {}
    for rf in sorted((r / "vram").glob("fe_*.bin")):
        m = re.match(r"fe_(\d+)_([a-z]+)_(\d+)$", rf.stem)
        if m:
            runs.setdefault((int(m[1]), m[2]), []).append(rf)
    for rf in sorted((r / "vram").glob("at_*.bin")):
        runs.setdefault((-1, "at"), []).append(rf)
    for (run, prog), files in sorted(runs.items()):
        fb_all, rest_all, frames_same, worst, far_max = Counter(), 0, 0, None, 0
        missing = 0
        for rf in files:
            pf = p / "vram" / rf.name
            if not pf.exists():
                missing += 1
                continue
            fb, rest, box = compare_vram_pair(rf, pf, FB_WIDTH.get(prog, 320))
            fb_all += fb
            far_max = max(far_max, fb["far"])
            rest_all += rest
            frames_same += not fb and not rest
            if rest and worst is None:
                worst = (rf.stem, rest, box)
        name = "VRAM at schedule frames" if prog == "at" else f"fe_{run}_{prog} VRAM"
        if missing == len(files):
            print(f"{name}: the port wrote no dumps (run it with the retail run's ST_FE_VRAM_EVERY / "
                  f"ST_VRAM_FRAMES)")
            continue
        good = not missing and not rest_all and far_max <= FAR_LIMIT
        verdict = "MATCH" if good else "MISMATCH" if prog in CHECKED else "differs (reported only)"
        print(f"{name}: {verdict}: {frames_same} of {len(files)} dumps identical; draw buffers "
              f"{dict(sorted(fb_all.items())) or 0} (far at most {far_max} a dump); rest of VRAM {rest_all} pixels"
              + (f"; {missing} port dumps missing" if missing else ""))
        if worst:
            x0, y0, x1, y1 = worst[2]
            print(f"  first rest-of-VRAM difference: {worst[0]}, {worst[1]} pixels in x {x0}-{x1} y {y0}-{y1}")
        if not good and prog in CHECKED:
            ok = False
    return ok


def main():
    r, p = Path(sys.argv[1]), Path(sys.argv[2])
    ok = compare_fe(r, p)
    ok = compare_movie(r, p) and ok
    if (r / "vram").is_dir():
        ok = compare_fe_vram(r, p) and ok
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
