#!/usr/bin/env python3
"""Compares two state captures (PCSX-Redux's state.lua and the port's --state-out).

usage: compare.py <retail state.txt> <port state.txt> [--frames N] [--ignore GROUP ...]

Prints how many main-loop frames match, the first frame where an entity's hash differs, which
entities differ there, and, when both sides wrote that frame's values (state.txt.full), every
differing value by name (fields.tsv). Also reports frames where the vblanks since frame 0 differ
(timing) separately from state. Exit code 0 when every compared frame matches.
"""
import argparse
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def load_fields():
    rows = []
    for line in (HERE / "fields.tsv").read_text().splitlines():
        if line.startswith("#"):
            continue
        f = line.split("\t")
        if f[2] == "skipped":
            continue
        rows.append(dict(group=f[0], path=f[1], type=f[2], size=int(f[5]), kind=f[6], run=int(f[7])))
    return rows


def read_state(path):
    groups, frames = [], []
    for line in open(path):
        if line.startswith("# groups"):
            groups = [(g.split(":")[0], int(g.split(":")[1])) for g in line.split()[2:]]
        elif line.startswith("F "):
            f = line.split()
            frames.append((int(f[1]), int(f[2]), f[3:]))
    return groups, frames


def read_full(path):
    out = {}
    p = Path(str(path) + ".full")
    if p.exists():
        for line in open(p):
            f = line.split()
            out[int(f[1])] = [int(x, 16) for x in f[2:]]
    return out


def entity_names(groups):
    names = []
    for g, n in groups:
        names += [g] if n == 1 else [f"{g}[{i}]" for i in range(n)]
    return names


def value_names(groups, fields):
    """one (entity, path, type) per value, in capture order"""
    by_group = {}
    for r in fields:
        by_group.setdefault(r["group"], []).append(r)
    out = []
    for g, n in groups:
        for e in range(n):
            ent = g if n == 1 else f"{g}[{e}]"
            for r in by_group[g]:
                for k in range(r["run"]):
                    out.append((ent, r["path"] if r["run"] == 1 else f"{r['path']} +{k}", r["type"], r["size"]))
    return out


def signed(v, size, typ):
    if typ.startswith(("s", "int", "short", "char", "long", "stgte")) and not typ.startswith("stgte_u"):
        bits = size * 8
        if v >= 1 << (bits - 1) and v < 1 << bits:
            return v - (1 << bits)
    return v


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("retail")
    ap.add_argument("port")
    ap.add_argument("--frames", type=int, default=0, help="compare at most this many frames")
    ap.add_argument("--ignore", nargs="*", default=[], help="groups to leave out")
    ap.add_argument("--max-entities", type=int, default=20)
    args = ap.parse_args()

    groups_r, fr = read_state(args.retail)
    groups_p, fp = read_state(args.port)
    if groups_r != groups_p:
        sys.exit("the captures watch different groups: regenerate both sides from one watch_gen")
    names = entity_names(groups_r)
    ignore = set(args.ignore)
    keep = [i for i, n in enumerate(names) if n.split("[")[0] not in ignore]
    n = min(len(fr), len(fp))
    if args.frames:
        n = min(n, args.frames)
    print(f"frames: retail {len(fr)}, port {len(fp)}; comparing {n}")

    timing = None
    first = None
    for i in range(n):
        if timing is None and fr[i][1] != fp[i][1]:
            timing = i
        if any(fr[i][2][k] != fp[i][2][k] for k in keep):
            first = i
            break
    if timing is not None:
        print(f"timing: vblanks since frame 0 first differ at frame {timing}: retail {fr[timing][1]}, port {fp[timing][1]}")
    else:
        print("timing: vblanks since frame 0 identical" + (f" up to frame {first}" if first is not None else ""))
    if first is None:
        print(f"MATCH: {n} frames identical" + (f" (ignoring {', '.join(sorted(ignore))})" if ignore else ""))
        return 0

    diff = [k for k in keep if fr[first][2][k] != fp[first][2][k]]
    print(f"FIRST DIVERGENCE at frame {first} (frames 0..{first - 1} match); {len(diff)} entities differ:")
    print("  " + " ".join(names[k] for k in diff[:args.max_entities]) + (" ..." if len(diff) > args.max_entities else ""))
    # how the divergence spreads over the next frames
    for j in range(first + 1, min(n, first + 200)):
        d = [k for k in keep if fr[j][2][k] != fp[j][2][k]]
        if len(d) != len(diff):
            print(f"  frame {j}: {len(d)} entities differ")
            break
    # every run of differing frames (a divergence can heal: a fade that ends, a timer reset)
    runs, start = [], None
    for j in range(first, n):
        bad = any(fr[j][2][k] != fp[j][2][k] for k in keep)
        if bad and start is None:
            start = j
        elif not bad and start is not None:
            runs.append((start, j - 1))
            start = None
    if start is not None:
        runs.append((start, n - 1))
    total = sum(b - a + 1 for a, b in runs)
    print(f"  {total} of {n} frames differ: " + ", ".join(f"{a}..{b}" if a != b else f"{a}" for a, b in runs[:12])
          + (" ..." if len(runs) > 12 else ""))

    vr, vp = read_full(args.retail), read_full(args.port)
    if first in vr and first in vp:
        vn = value_names(groups_r, load_fields())
        a, b = vr[first], vp[first]
        if len(a) != len(b) or len(a) != len(vn):
            print(f"value lines differ in length: {len(a)} / {len(b)} / {len(vn)} names")
        shown = 0
        for i, (x, y) in enumerate(zip(a, b)):
            if x != y and vn[i][0].split("[")[0] not in ignore:
                ent, path, typ, size = vn[i]
                print(f"  {ent}.{path} ({typ}): retail {signed(x, size, typ)} port {signed(y, size, typ)}")
                shown += 1
                if shown >= 60:
                    print("  ...")
                    break
    else:
        print(f"(rerun both sides with full values for frame {first} to name the fields: "
              f"state.lua ST_FULL={first}:{first}, port --state-full {first}:{first})")
    return 1


if __name__ == "__main__":
    sys.exit(main())
