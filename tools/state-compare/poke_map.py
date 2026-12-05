#!/usr/bin/env python3
"""Resolves a schedule's `poke8 <retail address> <value>` lines for the port (run_case.sh): each
address that lies in a watched leaf (watch_gen.lua's groups, fields.tsv's leaves) becomes
F:GROUP:ENTITY:OFFSET:VALUE, OFFSET the byte's offset in the port's layout of the entity. Prints
them comma-separated (the port's --poke). Others (s_end's mailbox, before ST.EXE) are left out.

usage: poke_map.py <schedule>
"""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main():
    groups = [(m[1], int(m[2], 16), int(m[3]), int(m[4]))
              for m in re.finditer(r"name = '(\w+)', base = (0x[0-9a-f]+), count = (\d+), stride = (\d+)",
                                   (HERE / "watch_gen.lua").read_text())]
    leaves = {}
    for line in (HERE / "fields.tsv").read_text().splitlines():
        f = line.split("\t")
        if line.startswith("#") or len(f) < 8 or f[2] == "skipped" or not f[3] or not f[4]:
            continue
        leaves.setdefault(f[0], []).append((int(f[3], 16), int(f[4], 16), int(f[5]) * int(f[7])))
    out = []
    for line in Path(sys.argv[1]).read_text().splitlines():
        w = line.split()
        if len(w) < 4 or w[1] != "poke8":
            continue
        frame, addr, value = int(w[0]), int(w[2], 0), int(w[3], 0)
        for name, base, count, stride in groups:
            if base == 0 or not base <= addr < base + count * stride:
                continue
            entity, off = divmod(addr - base, stride)
            hit = [o64 + off - o32 for o32, o64, n in leaves.get(name, []) if o32 <= off < o32 + n]
            if hit:
                out.append(f"{frame}:{name}:{entity}:{hit[0]}:{value}")
                break
        else:
            print(f"poke_map.py: {w[2]} is in no watched leaf; the port leaves it out", file=sys.stderr)
    print(",".join(out))


main()
