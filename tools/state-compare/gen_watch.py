#!/usr/bin/env python3
"""Generates the watch tables from watch_spec.py.

For every group it asks clang for the record layout of the group's type twice: as the PS1 lays
it out (a 32-bit little-endian target with 4-byte pointers: i686, which aligns like the R3000 for
every type the game uses) and as the port does (x86_64 with the port's flags). Leaves are paired
by member path; a leaf is watched when it is a scalar of the same size on both sides.

Outputs (both committed; rerun after the decomp submodule moves):
  game/st_state_watch.inc         the port's table: group bases, strides, leaf offsets
  tools/state-compare/watch_gen.lua   the same for PCSX-Redux, with retail addresses
  tools/state-compare/fields.tsv      one row per leaf: group, path, type, retail and port offsets
  game/st_timing_stages.inc       the main loop's stages (watch_spec.STAGES) for the timing replay

Usage: gen_watch.py [--build out/windows-clang]   (needs clang on PATH and a configured build,
whose decomp_src is the staged decomp; falls back to the decomp submodule)
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))
from watch_spec import GROUPS, STAGES  # noqa: E402

HEADERS = [
    "kf/lib/types.h", "game/core/data.h", "game/cd/cd.h", "game/world/vis.h", "game/effect/effect.h",
    "game/gfx/gfx.h", "game/input/pad.h", "game/world/lighting.h", "game/menu/menu.h",
]

SCALARS = {
    1: {"u8", "s8", "char", "u_char", "unsigned char", "signed char", "uint8_t", "int8_t"},
    2: {"u16", "s16", "short", "u_short", "unsigned short", "uint16_t", "int16_t"},
    4: {"u32", "s32", "int", "long", "u_long", "u_int", "unsigned int", "unsigned long", "uint32_t",
        "int32_t", "stgte_long", "unsigned"},
}
SIGNED = {"s8", "char", "signed char", "int8_t", "s16", "short", "int16_t", "s32", "int", "long",
          "int32_t", "stgte_long"}

KIND_CODES = {"raw": 0, "rel": 1, "tick": 2, "sound_tick": 5, "sound_voice": 6}
SPECIALS = {"rand_seed": 3, "play_time": 4}


def scalar_size(t):
    t = re.sub(r"\b(volatile|const)\b", "", t).strip()
    t = re.sub(r"\s+", " ", t)
    if t.startswith("enum "):
        return 4, t
    for size, names in SCALARS.items():
        if t in names:
            return size, t
    return None, t


class Node:
    def __init__(self, off, bits, depth, typ, name):
        self.off, self.bits, self.depth, self.typ, self.name = off, bits, depth, typ, name
        self.children = []


LINE = re.compile(r"^\s*(\d+)(?::(\d+)-(\d+))? \| (\s*)(.*)$")


def parse_layouts(text):
    """record name -> root Node (children = members, nested records expanded inline)"""
    records = {}
    for block in text.split("*** Dumping AST Record Layout")[1:]:
        lines = [m for m in (LINE.match(x) for x in block.splitlines()) if m]
        if not lines:
            continue
        head = lines[0].group(5)
        stack = []
        root = None
        for m in lines:
            off = int(m.group(1))
            bits = (int(m.group(2)), int(m.group(3))) if m.group(2) else None
            depth = len(m.group(4)) // 2
            body = m.group(5)
            if depth == 0:
                root = Node(off, bits, 0, body, "")
                stack = [root]
                continue
            if body.endswith(")") and ("(anonymous" in body or "(unnamed" in body):
                typ, name = body, ""
            else:
                typ, _, name = body.rpartition(" ")
            node = Node(off, bits, depth, typ, name)
            while stack and stack[-1].depth >= depth:
                stack.pop()
            stack[-1].children.append(node)
            stack.append(node)
        records[head] = root
    return records


def array_dims(typ):
    dims = [int(d) for d in re.findall(r"\[(\d+)\]", typ)]
    return re.sub(r"\[\d+\]", "", typ).strip(), dims


def has_pointer(node):
    if "*" in node.typ:
        return True
    return any(has_pointer(c) for c in node.children)


def is_union(node):
    return node.typ.startswith("union") or (
        len(node.children) >= 2 and all(c.off == node.off for c in node.children))


def leaves(node, path, out, skipped):
    """(path, offset, size, type) for every scalar under node. An array of records gives one
    (path, offset, None, ("array", elem type, dims)) entry, expanded in a later pass."""
    for c in node.children:
        p = f"{path}.{c.name}" if path and c.name else (c.name or path)
        if c.bits is not None:
            out.append((f"{p}@{c.off}", c.off, 1, "bitfield"))
            continue
        if "*" in c.typ:
            skipped.append((p, "pointer"))
            continue
        elem, dims = array_dims(c.typ)
        if c.children and not dims:
            if is_union(c):
                if has_pointer(c):
                    skipped.append((p, "union with a pointer"))
                    continue
                sub = Node(c.off, None, c.depth, c.typ, c.name)
                sub.children = [c.children[0]]
                leaves(sub, p, out, skipped)
            else:
                leaves(c, p, out, skipped)
            continue
        size, t = scalar_size(elem)
        if dims:
            if size is None:
                out.append((p, c.off, None, ("array", elem, dims)))
                continue
            n = 1
            for d in dims:
                n *= d
            for i in range(n):
                idx, r = [], i
                for d in reversed(dims):
                    idx.append(r % d)
                    r //= d
                out.append((p + "".join(f"[{x}]" for x in reversed(idx)), c.off + i * size, size, t))
            continue
        if size is None:
            # a typedef this table does not know: function pointers (StCdDone, AreaHook), ...
            skipped.append((p, f"type {elem} (not a known scalar)"))
            continue
        out.append((p, c.off, size, t))


def clang_flags(build, target):
    src = build / "decomp_src" if (build / "decomp_src" / "include").is_dir() else ROOT / "decomp"
    flags = [f"--target={target}", "-mno-ms-bitfields", "-fsigned-char", "-fno-common",
             f"-I{ROOT/'port/override'}", f"-I{src/'include'}", f"-I{ROOT/'port/sdk/include'}",
             f"-I{ROOT/'port/include'}", "-include", str(ROOT / "port/sdk/include/MEMORY.H"),
             "-DNULL=((void *)0)", "-DSTGTE_HAVE_LIBGPU", "-DSTGTE_NO_HOST_HEADERS"]
    return flags


def run_clang(build, target, source, extra):
    with tempfile.TemporaryDirectory() as tmp:
        c = Path(tmp) / "probe.c"
        c.write_text(source)
        out = Path(tmp) / "probe.s"
        cmd = ["clang", *clang_flags(build, target), *extra, "-o", str(out), str(c)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            sys.stderr.write(r.stderr)
            raise SystemExit(f"clang failed for {target}")
        return r.stdout, (out.read_text() if out.exists() else "")


def element_expr(g):
    e = g["symbol"]
    if g.get("path"):
        e += "." + g["path"]
    if g.get("count"):
        e += "[0]"
    return e


def probe_source(groups, arrays):
    lines = [f"#include <{h}>" for h in HEADERS]
    for i, g in enumerate(groups):
        lines.append(f"struct W{i} {{ __typeof__({element_expr(g)}) v; }};")
        lines.append(f"struct W{i} *w{i};")
    for j, (gi, path, elem) in enumerate(arrays):
        lines.append(f"struct A{j} {{ __typeof__({element_expr(groups[gi])}.{path}[0]) v; }};")
        lines.append(f"struct A{j} *a{j};")
    vals = []
    for i, g in enumerate(groups):
        base = f"__builtin_offsetof(__typeof__({g['symbol']}), {g['path']})" if g.get("path") else "0"
        vals += [base, f"sizeof({element_expr(g)})"]
    lines.append("unsigned int probe_values[] = { " + ", ".join(vals) + " };")
    return "\n".join(lines) + "\n"


def asm_values(asm):
    m = re.search(r"probe_values:[^\n]*\n((?:\s*\.(?:long|int)\s+\S+[^\n]*\n)+)", asm)
    if not m:
        raise SystemExit("probe_values not found in the assembly")
    return [int(v, 0) for v in re.findall(r"\.(?:long|int)\s+(\S+)", m.group(1))]


def records_of(text, prefix, count):
    recs = parse_layouts(text)
    out = []
    for i in range(count):
        key = f"struct {prefix}{i}"
        if key not in recs:
            raise SystemExit(f"no layout for {key}")
        root = recs[key]
        # root -> member v -> its members
        v = root.children[0]
        out.append(v)
    return out


def collect(groups, build):
    """per group: list of leaves (path, off32, off64, size, type), skipped list, base32/64, stride32/64"""
    arrays = []  # (group index, path, elem) arrays of records found in pass 1, expanded in pass 2
    for _pass in range(5):
        src = probe_source(groups, arrays)
        res = {}
        for tgt in ("i686-w64-mingw32", "x86_64-w64-mingw32"):
            dump, _ = run_clang(build, tgt, src, ["-fsyntax-only", "-Xclang", "-fdump-record-layouts-complete"])
            _, asm = run_clang(build, tgt, src, ["-S", "-O0"])
            res[tgt] = (dump, asm_values(asm))
        new_arrays = []
        out = []
        for i, g in enumerate(groups):
            sides = {}
            for tgt in res:
                v = records_of(res[tgt][0], "W", len(groups))[i]
                lv, sk = [], []
                if v.children:
                    leaves(v, "", lv, sk)
                else:
                    size, t = scalar_size(v.typ)
                    lv.append(("", 0, size, t))
                # expand arrays of records (at any depth) with the later passes' layouts
                arecs = records_of(res[tgt][0], "A", len(arrays)) if arrays else []
                expanded = []

                def expand(items, sk=sk):
                    for (p, off, size, t) in items:
                        if not (size is None and isinstance(t, tuple)):
                            expanded.append((p, off, size, t))
                            continue
                        canon = re.sub(r"\[\d+\]", "[0]", p)
                        idx = next((j for j, a in enumerate(arrays) if (a[0], a[1]) == (i, canon)), None)
                        if idx is None:
                            if (i, canon) not in [(a[0], a[1]) for a in new_arrays]:
                                new_arrays.append((i, canon, t[1]))
                            expanded.append((p, off, None, "unresolved"))
                            continue
                        el, esk = [], []
                        if arecs[idx].children:
                            leaves(arecs[idx], "", el, esk)
                        n = 1
                        for d in t[2]:
                            n *= d
                        stride = elem_size(res[tgt][0], f"A{idx}")
                        sk += [(f"{canon}[*].{q}", why) for q, why in esk if "[*]" not in canon]
                        for k in range(n):
                            expand([(f"{p}[{k}]" + (f".{ep}" if ep else ""), off + k * stride + eoff, es, et)
                                    for (ep, eoff, es, et) in el])

                expand(lv)
                sides[tgt] = (expanded, sk)
            out.append(sides)
        if not new_arrays:
            break
        arrays += new_arrays
    vals32 = res["i686-w64-mingw32"][1]
    vals64 = res["x86_64-w64-mingw32"][1]
    result = []
    for i, g in enumerate(groups):
        l32, sk32 = out[i]["i686-w64-mingw32"]
        l64, _ = out[i]["x86_64-w64-mingw32"]
        m64 = {p: (o, s, t) for p, o, s, t in l64}
        paired, skipped = [], list(sk32)
        for p, o, s, t in l32:
            if p not in m64:
                skipped.append((p, "not in the port's layout"))
                continue
            o64, s64, t64 = m64[p]
            if s != s64 or s is None:
                skipped.append((p, f"size {s} vs {s64}"))
                continue
            paired.append((p, o, o64, s, t))
        result.append(dict(leaves=paired, skipped=skipped, base32=vals32[2 * i], stride32=vals32[2 * i + 1],
                           base64=vals64[2 * i], stride64=vals64[2 * i + 1]))
    return result


def elem_size(dump, name):
    m = re.search(r"\| struct " + re.escape(name) + r"\n(?:.*\n)*?\s*\| \[sizeof=(\d+),", dump)
    if not m:
        raise SystemExit(f"no size for {name}")
    return int(m.group(1))


def selected(path, g):
    top = re.split(r"[.\[@]", path)[0]
    if "only" in g:
        if not any(path == o or path.startswith(o + ".") or path.startswith(o + "[") or path.startswith(o + "@")
                   for o in g["only"]):
            return None
    for e, why in g.get("exclude", {}).items():
        if path == e or path.startswith(e + ".") or path.startswith(e + "[") or path.startswith(e + "@"):
            return why
    return True


def kind_of(path, g):
    for k, v in g.get("kinds", {}).items():
        if path == k or path.startswith(k + ".") or path.startswith(k + "["):
            return v
    return "raw"


def data_addresses():
    addr = {}
    tsv = ROOT / "decomp/config/retail/data_identities.tsv"
    for line in tsv.read_text().splitlines():
        f = line.split("\t")
        if len(f) > 3 and f[0] == "ST.EXE" and f[1].startswith("0x"):
            addr[f[3]] = int(f[1], 16)
    return addr


def function_addresses():
    addr = {}
    tsv = ROOT / "decomp/config/retail/function_identities.tsv"
    for line in tsv.read_text().splitlines():
        f = line.split("\t")
        if len(f) > 2 and f[0] == "ST.EXE" and f[1].startswith("0x"):
            addr[f[2]] = int(f[1], 16)
    return addr


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", default=str(ROOT / "out/windows-clang"))
    args = ap.parse_args()
    build = Path(args.build)

    struct_groups = [g for g in GROUPS if "symbol" in g]
    info = collect(struct_groups, build)
    addr = data_addresses()

    rows = []  # fields.tsv
    c_groups, c_leaves, lua_groups, lua_leaves = [], [], [], []
    sizes = []
    gi_struct = 0
    for g in GROUPS:
        first = len(c_leaves)
        if "special" in g:
            for s in g["special"]:
                c_leaves.append((0, 4, SPECIALS[s], 1))
                lua_leaves.append((0, 4, SPECIALS[s], 1))
                rows.append((g["name"], s, "u32", "", "", 4, s, 1))
            c_groups.append((g["name"], "0", 1, 0, first, len(c_leaves) - first))
            lua_groups.append((g["name"], 0, 1, 0, first, len(lua_leaves) - first))
            continue
        inf = info[gi_struct]
        gi_struct += 1
        reported = set()
        picked = []
        for p, o32, o64, s, t in inf["leaves"]:
            sel = selected(p, g)
            if sel is not True:
                if sel is not None and sel not in reported:
                    reported.add(sel)
                    inf["skipped"].append((re.split(r"[.\[@]", p)[0], sel))
                continue
            picked.append([p, o32, o64, s, t if isinstance(t, str) else "?", kind_of(p, g), 1])
        # runs: consecutive leaves of one size and kind, contiguous on both sides
        runs = []
        for leaf in picked:
            r = runs[-1] if runs else None
            if (r and r[3] == leaf[3] and r[5] == leaf[5] and r[5] == "raw"
                    and leaf[1] == r[1] + r[3] * r[6] and leaf[2] == r[2] + r[3] * r[6]):
                r[6] += 1
            else:
                runs.append(list(leaf))
        for p, o32, o64, s, t, k, n in runs:
            c_leaves.append((o64, s, KIND_CODES[k], n))
            lua_leaves.append((o32, s, KIND_CODES[k], n))
            rows.append((g["name"], p, t, hex(o32), hex(o64), s, k, n))
        n = len(c_leaves) - first
        if n == 0:
            raise SystemExit(f"group {g['name']} watches nothing")
        sym = g["symbol"]
        if sym not in addr:
            raise SystemExit(f"{sym}: no retail address in data_identities.tsv")
        count = g.get("count", 1)
        c_base = f"(const unsigned char *)&{sym}" + (f" + {inf['base64']}" if inf["base64"] else "")
        c_groups.append((g["name"], c_base, count, inf["stride64"], first, n))
        lua_groups.append((g["name"], addr[sym] + inf["base32"], count, inf["stride32"], first, n))
        sizes.append((element_expr(g), inf["stride64"], inf["stride32"]))
        for p, why in inf["skipped"]:
            rows.append((g["name"], p, "skipped", "", "", "", why, 0))

    gen = "generated by tools/state-compare/gen_watch.py from watch_spec.py; do not edit"
    inc = [f"/* {gen} */", ""]
    for e, s64, _ in sizes:
        inc.append(f"_Static_assert(sizeof({e}) == {s64}, \"watch tables are stale: rerun gen_watch.py\");")
    inc.append("")
    inc.append(f"#define WATCH_LEAF_COUNT {len(c_leaves)}")
    inc.append(f"#define WATCH_GROUP_COUNT {len(c_groups)}")
    inc.append(f"#define WATCH_VALUE_COUNT {sum(c * sum(l[3] for l in c_leaves[f:f + n]) for _, _, c, _, f, n in c_groups)}")
    inc.append(f"#define WATCH_HASH_COUNT {sum(c for _, _, c, _, _, _ in c_groups)}")
    inc.append("static const WatchLeaf watch_leaves[WATCH_LEAF_COUNT] = {")
    for o, s, k, n in c_leaves:
        inc.append(f"    {{ {o}, {s}, {k}, {n} }},")
    inc.append("};")
    inc.append("static const WatchGroup watch_groups[WATCH_GROUP_COUNT] = {")
    for name, base, count, stride, first, n in c_groups:
        b = "NULL" if base == "0" else base
        inc.append(f"    {{ \"{name}\", {b}, {count}, {stride}, {first}, {n} }},")
    inc.append("};")
    (ROOT / "game/st_state_watch.inc").write_text("\n".join(inc) + "\n")

    lua = [f"-- {gen}", "return {", "  groups = {"]
    for name, base, count, stride, first, n in lua_groups:
        lua.append(f"    {{ name = '{name}', base = 0x{base:08x}, count = {count}, stride = {stride}, first = {first}, n = {n} }},")
    lua.append("  },")
    lua.append("  -- offset, size, kind, run length (kind 0 raw, 1 rel, 2 tick, 3 rand seed, 4 play time, 5 sound tick, 6 sound voice)")
    lua.append("  leaves = {")
    for o, s, k, n in lua_leaves:
        lua.append(f"    {{ {o}, {s}, {k}, {n} }},")
    lua.append("  },")
    faddr = function_addresses()
    lua.append("  -- the main loop's stages (watch_spec.STAGES): name, retail address")
    lua.append("  stages = {")
    for name in STAGES:
        if name not in faddr:
            raise SystemExit(f"stage {name}: not in function_identities.tsv")
        lua.append(f"    {{ '{name}', 0x{faddr[name]:08x} }},")
    lua.append("  },")
    lua.append("}")
    (HERE / "watch_gen.lua").write_text("\n".join(lua) + "\n")
    stages = [f"/* {gen} */", "/* STAGE(name): the main loop's stages, in order (port/sdk/timing.c) */"]
    stages += [f"STAGE({name})" for name in STAGES]
    (ROOT / "game/st_timing_stages.inc").write_text("\n".join(stages) + "\n")

    with open(HERE / "fields.tsv", "w", newline="\n") as f:
        f.write(f"# {gen}\n# group\tpath\ttype\tretail_offset\tport_offset\tsize\tkind_or_skip_reason\n")
        for r in rows:
            f.write("\t".join(str(x) for x in r) + "\n")
    total = sum(c * sum(l[3] for l in lua_leaves[f:f + n]) for _, _, c, _, f, n in lua_groups)
    print(f"{len(c_groups)} groups, {len(c_leaves)} leaf runs, {total} values per frame")


if __name__ == "__main__":
    main()
