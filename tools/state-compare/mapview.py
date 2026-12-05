"""Route planning: a top-down text map of the loaded area from a RAM dump (planner.lua's `dump`).
The area's map blocks (vis_records, 0x8017bed0, 12 bytes: part, region, ..., zone, cell x/y/z) are
drawn by cell: each cell shows the letter of the highest block's level (y; the player's eye is about
0.4 above the floor, larger y is lower), objects and creatures from ramview.py are marked over it.

usage: mapview.py <dump.ram> [x0 x1 z0 z1]
"""
import struct
import sys

ram = open(sys.argv[1], "rb").read()


def u8(a): return ram[a & 0x1FFFFF]
def s32(a): return struct.unpack_from("<i", ram, a & 0x1FFFFF)[0]


blocks = []
for i in range(8192):
    b = 0x8017BED0 + i * 12
    rec = ram[b & 0x1FFFFF:(b & 0x1FFFFF) + 12]
    if rec == bytes(12) or rec[8] == 0:
        break
    if 8 <= rec[8] <= 120 and 8 <= rec[10] <= 120 and 8 <= rec[9] <= 120:
        blocks.append((rec[8], rec[9], rec[10], rec[0], rec[7]))
print(f"{len(blocks)} blocks")
cells = {}
for x, y, z, part, zone in blocks:
    cells.setdefault((x, z), []).append(y)
xs = [k[0] for k in cells]
zs = [k[1] for k in cells]
x0, x1, z0, z1 = (min(xs), max(xs), min(zs), max(zs))
if len(sys.argv) >= 6:
    x0, x1, z0, z1 = map(int, sys.argv[2:6])
levels = sorted({y for v in cells.values() for y in v})
print("levels (y):", " ".join(f"{chr(65 + i)}={y}" for i, y in enumerate(levels)))
marks = {}
V = 0x80198F28
marks[(s32(V + 0x248) >> 12, s32(V + 0x250) >> 12)] = "@"
for i in range(240):
    e = 0x801C2230 + i * 88
    k = u8(e + 5)
    if k in (224, 237, 239, 14, 226):
        marks[(s32(e + 0x24) >> 12, s32(e + 0x2C) >> 12)] = {224: "S", 237: "W", 239: "W", 14: "$", 226: "+"}[k]
    elif k in (0, 1, 50, 51, 52):
        marks.setdefault((s32(e + 0x24) >> 12, s32(e + 0x2C) >> 12), "D")
for i in range(64):
    c = 0x801BA138 + i * 212
    if u8(c) != 255 and u8(c + 5) in (1, 2):
        marks.setdefault((s32(c + 0x74) >> 12, s32(c + 0x7C) >> 12), "c")
print("     " + "".join(f"{x % 100:<2d}"[0] if x % 5 == 0 else " " for x in range(x0, x1 + 1)))
for z in range(z1, z0 - 1, -1):
    row = []
    for x in range(x0, x1 + 1):
        if (x, z) in marks:
            row.append(marks[(x, z)])
        elif (x, z) in cells:
            row.append(chr(97 + levels.index(min(cells[(x, z)]))))
        else:
            row.append(".")
    print(f"z{z:3d} " + "".join(row))
print("x axis: tens digit every 5 cells from x0 =", x0, "; @ player, S sequence, W warp, D door/gate, $ save, + healing, c creature")
