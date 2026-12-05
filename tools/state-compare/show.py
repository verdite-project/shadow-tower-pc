#!/usr/bin/env python3
"""Prints watched values of one frame side by side (from the state.txt.full files).

usage: show.py <retail state.txt> <port state.txt> <frame> <name filter (substring)> [--all]
"""
import sys

from compare import load_fields, read_full, read_state, signed, value_names


def main():
    r, p, frame, flt = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
    show_all = "--all" in sys.argv
    groups, _ = read_state(r)
    vn = value_names(groups, load_fields())
    a, b = read_full(r).get(frame), read_full(p).get(frame)
    if a is None or b is None:
        sys.exit(f"frame {frame} has no values on one side")
    for i, (ent, path, typ, size) in enumerate(vn):
        name = f"{ent}.{path}"
        if flt in name and (show_all or a[i] != b[i]):
            mark = "" if a[i] == b[i] else "   <-- differs"
            print(f"{name:60s} retail {signed(a[i], size, typ):>12} port {signed(b[i], size, typ):>12}{mark}")


if __name__ == "__main__":
    main()
