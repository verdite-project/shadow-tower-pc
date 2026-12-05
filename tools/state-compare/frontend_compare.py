#!/usr/bin/env python3
"""Compares the front-end programs' captures and the movies' MDEC output of a PCSX-Redux run
and a port run (README.md, "Front-end programs").

usage: frontend_compare.py <retail run dir> <port run dir>

- fe_<run>_<program>.txt: per front-end run, the frames' group hashes (F) and watched words (V);
  prints, per run, how many frames match, the first differing frame, its groups and words.
- movie.txt / movie.bin: one line per MDEC transfer (a column of macroblocks) and the first
  transfers' pixels; prints how many match and, for the kept pixels, how the differing bytes
  differ (count, largest difference, a histogram).
Exit code 0 when everything compared matches.
"""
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


def main():
    r, p = Path(sys.argv[1]), Path(sys.argv[2])
    ok = compare_fe(r, p)
    ok = compare_movie(r, p) and ok
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
