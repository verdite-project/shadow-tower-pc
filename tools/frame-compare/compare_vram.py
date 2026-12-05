"""Compares the port's VRAM with the retail game's in PCSX-Redux, frame by frame (README.md).

usage: compare_vram.py <retail vram dir> <port vram dir> [--diff-dir DIR] [--worst N] [--json FILE]

Each directory holds vram_NNNNNN.bin files (1 MiB: 1024x512 little-endian halfwords), written at the
same captured main-loop frames by state.lua (ST_VRAM_EVERY) and the port (--vram-out). Prints, per
frame and in total, how many pixels match, split into the frame buffers (x < 320 or 640, the two
draw buffers the game uses: y 0..479) and the rest of VRAM (textures and CLUTs), and sorts the
differing frame-buffer pixels into classes:

  mask      only bit 15 differs
  off-by-1  every 5-bit channel within 1 (interpolation rounding, dithering)
  near      every channel within 3 (blend and dither rounding, a texel off by one in a smooth texture)
  far       anything else (a pixel covered on one side only, another texel, another primitive)

With --diff-dir, writes for the worst frames a PNG of the retail frame buffers, the port's, and a
map of the classes (white: same; green: off-by-1; yellow: near; red: far; blue: mask).
Needs numpy (and Pillow for --diff-dir).
"""
import argparse
import json
import re
import sys
from pathlib import Path

import numpy as np

W, H = 1024, 512


def load(path):
    a = np.fromfile(path, dtype="<u2")
    if a.size < W * H:
        raise SystemExit(f"{path}: {a.size * 2} bytes, not a 1 MiB VRAM dump")
    return a[: W * H].reshape(H, W)


def channels(v):
    return v & 31, (v >> 5) & 31, (v >> 10) & 31


def classify(r, p):
    """per pixel: 0 same, 1 mask, 2 off-by-1, 3 near, 4 far"""
    out = np.zeros(r.shape, dtype=np.uint8)
    diff = r != p
    rc, pc = channels(r.astype(np.int32)), channels(p.astype(np.int32))
    dmax = np.maximum.reduce([np.abs(a - b) for a, b in zip(rc, pc)])
    out[diff & (dmax == 0)] = 1
    out[diff & (dmax == 1)] = 2
    out[diff & (dmax > 1) & (dmax <= 3)] = 3
    out[diff & (dmax > 3)] = 4
    return out


def to_rgb(v):
    r, g, b = channels(v.astype(np.uint32))
    return np.stack([(r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2)], axis=-1).astype(np.uint8)


def op_name(op):
    """the primitive class of a GP0 command byte (the port's .ops beside each dump)"""
    if op == 0:
        return "not drawn"
    if op == 0x02:
        return "fill"
    if 0x20 <= op < 0x40:
        name = ("G" if op & 0x10 else "F") + ("T" if op & 0x04 else "") + ("4" if op & 0x08 else "3")
        return name + (" raw" if op & 0x04 and op & 0x01 else "") + (" semi" if op & 0x02 else "")
    if 0x40 <= op < 0x60:
        return "line" + (" semi" if op & 0x02 else "")
    if 0x60 <= op < 0x80:
        return ("SPRT" if op & 0x04 else "TILE") + (" semi" if op & 0x02 else "")
    if 0x80 <= op < 0xa0:
        return "MoveImage"
    if 0xa0 <= op < 0xc0:
        return "LoadImage"
    return f"op {op:02x}"


CLASS_COLORS = np.array([[255, 255, 255], [0, 0, 255], [0, 200, 0], [230, 200, 0], [255, 0, 0]], dtype=np.uint8)
CLASS_NAMES = ["same", "mask", "off-by-1", "near", "far"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("retail")
    ap.add_argument("port")
    ap.add_argument("--fb-width", type=int, default=320, help="frame buffer width (640 for the 640-wide menus)")
    ap.add_argument("--diff-dir")
    ap.add_argument("--worst", type=int, default=4)
    ap.add_argument("--json")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()

    rdir, pdir = Path(args.retail), Path(args.port)
    frames = sorted(int(m.group(1)) for f in rdir.glob("vram_*.bin") if (m := re.match(r"vram_(\d+)\.bin", f.name)))
    frames = [f for f in frames if (pdir / f"vram_{f:06d}.bin").exists()]
    if not frames:
        raise SystemExit(f"no frames in both {rdir} and {pdir}")

    fbw = args.fb_width
    total = {"frames": 0, "frames_vram_identical": 0, "frames_fb_identical": 0, "fb_pixels": 0, "fb_same": 0,
             "tex_pixels": 0, "tex_same": 0, "classes": [0] * 5}
    rows = []
    by_op = {}  # primitive class -> [pixels, differing, off-by-1, near, far]
    for f in frames:
        r, p = load(rdir / f"vram_{f:06d}.bin"), load(pdir / f"vram_{f:06d}.bin")
        fb_r, fb_p = r[:480, :fbw], p[:480, :fbw]
        cls = classify(fb_r, fb_p)
        ops_path = pdir / f"vram_{f:06d}.bin.ops"
        if ops_path.exists():
            ops = np.fromfile(ops_path, dtype=np.uint8)[: W * H].reshape(H, W)[:480, :fbw]
            for op in np.unique(ops):
                sel = ops == op
                c = cls[sel]
                e = by_op.setdefault(op_name(int(op)), [0, 0, 0, 0, 0])
                e[0] += int(sel.sum())
                e[1] += int((c != 0).sum())
                e[2] += int((c == 2).sum())
                e[3] += int((c == 3).sum())
                e[4] += int((c == 4).sum())
        counts = [int((cls == k).sum()) for k in range(5)]
        tex_mask = np.ones((H, W), dtype=bool)
        tex_mask[:480, :fbw] = False
        tex_same = int(((r == p) & tex_mask).sum())
        tex_pixels = int(tex_mask.sum())
        row = {"frame": f, "fb_same": counts[0], "fb_pixels": fb_r.size, "classes": counts,
               "tex_same": tex_same, "tex_pixels": tex_pixels}
        rows.append(row)
        total["frames"] += 1
        total["frames_vram_identical"] += int(counts[0] == fb_r.size and tex_same == tex_pixels)
        total["frames_fb_identical"] += int(counts[0] == fb_r.size)
        total["fb_pixels"] += fb_r.size
        total["fb_same"] += counts[0]
        total["tex_pixels"] += tex_pixels
        total["tex_same"] += tex_same
        for k in range(5):
            total["classes"][k] += counts[k]
        if not args.quiet:
            d = fb_r.size - counts[0]
            print(f"frame {f:5d}: frame buffers {100.0 * counts[0] / fb_r.size:8.4f}% same ({d} differ: "
                  + ", ".join(f"{CLASS_NAMES[k]} {counts[k]}" for k in range(1, 5))
                  + f"); textures {100.0 * tex_same / tex_pixels:8.4f}% same ({tex_pixels - tex_same} differ)")

    d = total["fb_pixels"] - total["fb_same"]
    print(f"TOTAL {total['frames']} frames: VRAM identical in {total['frames_vram_identical']}, frame buffers "
          f"identical in {total['frames_fb_identical']}; frame buffers {100.0 * total['fb_same'] / total['fb_pixels']:.4f}% "
          f"same ({d} differ: " + ", ".join(f"{CLASS_NAMES[k]} {total['classes'][k]}" for k in range(1, 5))
          + f"); textures {100.0 * total['tex_same'] / total['tex_pixels']:.4f}% same")
    if by_op:
        print("by the primitive that drew the port's pixel (all frames): pixels, differing (off-by-1, near, far)")
        for name, e in sorted(by_op.items(), key=lambda kv: -kv[1][1]):
            print(f"  {name:14s} {e[0]:9d} px  {e[1]:8d} differ ({100.0 * e[1] / max(e[0], 1):6.3f}%: "
                  f"{e[2]} off-by-1, {e[3]} near, {e[4]} far)")
    if args.json:
        Path(args.json).write_text(json.dumps({"total": total, "frames": rows, "by_primitive": by_op}, indent=1))
    if args.diff_dir:
        from PIL import Image

        out = Path(args.diff_dir)
        out.mkdir(parents=True, exist_ok=True)
        worst = sorted(rows, key=lambda x: x["fb_same"])[: args.worst]
        for row in worst:
            f = row["frame"]
            r, p = load(rdir / f"vram_{f:06d}.bin"), load(pdir / f"vram_{f:06d}.bin")
            fb_r, fb_p = r[:480, :fbw], p[:480, :fbw]
            cls = classify(fb_r, fb_p)
            img = np.concatenate([to_rgb(fb_r), to_rgb(fb_p), CLASS_COLORS[cls]], axis=1)
            Image.fromarray(img).save(out / f"diff_{f:06d}.png")
            vr, vp = to_rgb(r), to_rgb(p)
            Image.fromarray(np.concatenate([vr, vp], axis=0)).save(out / f"vram_{f:06d}.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
