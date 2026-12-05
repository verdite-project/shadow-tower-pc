"""Route planning: what a RAM dump (planner.lua's `dump`) holds about the area. Prints the player,
the area objects (table B: doors, warps, sequences, save points, ...), the live creatures (table A)
and the ground items (table C), with positions in cells (0x1000 units). Retail addresses.

usage: ramview.py <dump.ram> [--all-objects]
"""
import struct
import sys

KINDS = {0: "door", 1: "model_door", 14: "save_point", 50: "gate", 51: "item_gate", 52: "group_gate",
         224: "sequence", 225: "message", 226: "healing", 236: "sound", 237: "warp", 239: "walk_in_warp"}

ram = open(sys.argv[1], "rb").read()
show_all = "--all-objects" in sys.argv


def u8(a): return ram[a & 0x1FFFFF]
def u16(a): return struct.unpack_from("<H", ram, a & 0x1FFFFF)[0]
def s16(a): return struct.unpack_from("<h", ram, a & 0x1FFFFF)[0]
def s32(a): return struct.unpack_from("<i", ram, a & 0x1FFFFF)[0]


def cell(x): return f"{x / 4096:7.2f}"


V = 0x80198F28
print(f"area loaded {u8(0x801B5924)} request {u8(0x801B5930)} loading {s16(0x801B5920)}")
print(f"player pos ({cell(s32(V + 0x248))},{cell(s32(V + 0x24C))},{cell(s32(V + 0x250))}) "
      f"head {u16(V + 0x268)} hp {u16(V + 2)}/{u16(V)} state {u8(V + 0x218)}")

print("objects (table B):")
for i in range(240):
    e = 0x801C2230 + i * 88
    kind = u8(e + 5)
    if kind == 255 and not show_all:
        continue
    if kind == 236 and not show_all:
        continue
    params = bytes(ram[(e + 0x48) & 0x1FFFFF:(e + 0x50) & 0x1FFFFF]).hex()
    kd = bytes(ram[(e + 0x50) & 0x1FFFFF:(e + 0x58) & 0x1FFFFF]).hex()
    print(f"  #{i:3d} kind {kind:3d} {KINDS.get(kind, ''):12s} pos ({cell(s32(e + 0x24))},{cell(s32(e + 0x28))},"
          f"{cell(s32(e + 0x2C))}) yaw {s16(e + 0x36) & 0xFFF:4d} state {u16(e + 0xC):3d} vis {u8(e)} "
          f"params {params} kd {kd}")

print("creatures (table A):")
for i in range(64):
    c = 0x801BA138 + i * 212
    if u8(c) == 255:
        continue
    print(f"  #{i:2d} type {u8(c + 2):3d} state {u8(c + 5)} kind {u8(c + 1)} hp {u16(c + 0x2C):4d} "
          f"pos ({cell(s32(c + 0x74))},{cell(s32(c + 0x78))},{cell(s32(c + 0x7C))}) zone {u8(c + 7)} "
          f"drops {u16(c + 0x10)}/{u16(c + 0x12)}/{u16(c + 0x14)} action {s32(c + 0x44):#x} vis {u8(c + 3)}")

print("ground items (table C):")
for i in range(64):
    g = 0x801CAE08 + i * 48
    if u16(g) == 0xFFFF:
        continue
    print(f"  #{i:2d} item {u16(g):4d} state {u8(g + 0x22)} pos ({cell(s32(g + 8))},{cell(s32(g + 12))},"
          f"{cell(s32(g + 16))}) area {u8(g + 0x2C)}")
