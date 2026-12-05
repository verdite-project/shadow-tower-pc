#!/usr/bin/env python3
"""z-spots: views where the native renderer's depth test once lost a decal to the surface it lies on.

docs/M2_MODELS.md section 4 (decal-zfight). Each spot is a quick save (kept outside git: the save data
is a player's; give its folder with --saves or ST_ZSPOTS), an --input script that turns the view, and a
colour that only the decal has. The spot is played headless and silent with the native renderer
(modern, 4x MSAA) and every picture is dumped; a picture fails when the decal's pixels drop to under a
quarter of what the pictures three before and three after show (the decal vanished for a picture or two
while the view moved a little: a depth fight), not when it leaves the screen.

    python tools/zspots/zspot_test.py --exe out/windows-clang-compare/shadowtower.exe \
        --disc "Shadow Tower (USA).cue" --saves E:/code/st-builds/bugs [--keep DIR] [spot...]

The program must be a comparison build (--input). Needs Pillow and numpy. Exit 0: every spot passed.
"""
import argparse
import glob
import os
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))

# name: quick save (relative to the saves folder), input script (relative to this folder), main-loop frames,
# the decal's colour test, the first picture to judge (after the area banner)
SPOTS = {
    "decal_area4": {
        "save": "zfight-decal-1205/quick1.stquick",
        "input": "decal_area4_look.txt",
        "frames": 360,
        "colour": "red",  # the painted writing: red over grey-brown stone
        "from": 41,
    },
}


def decal_pixels(path, colour):
    a = np.asarray(Image.open(path).convert("RGB")).astype(int)
    a = a[int(a.shape[0] * 0.18):]  # (below the HP and MP bars, which have a pink line)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    if colour == "red":
        return int(((r > g + 20) & (r > b + 20)).sum())
    raise ValueError(colour)


def run_spot(name, spot, args, out):
    save = os.path.join(args.saves, spot["save"])
    if not os.path.exists(save):
        print(f"{name}: SKIP (no {save})")
        return None
    os.makedirs(out, exist_ok=True)
    data = os.path.join(out, "data")
    os.makedirs(data, exist_ok=True)
    env = dict(os.environ, ST_DATA_DIR=data)
    cmd = [os.path.abspath(args.exe), "--disc", args.disc, "--headless", "--no-audio", "--start", "st", "--quick-load", save,
           "--renderer", "native", "--window", "1280x720", "--msaa", "4", "--frames", str(spot["frames"]),
           "--max-vblanks", str(spot["frames"] * 4 + 2000), "--input", os.path.join(HERE, spot["input"]),
           "--input-sync", "0", "--dump-frames", os.path.join(out, "pictures")]
    with open(os.path.join(out, "log.txt"), "w") as log:
        rc = subprocess.call(cmd, stdout=log, stderr=subprocess.STDOUT, env=env)
    pictures = sorted(glob.glob(os.path.join(out, "pictures", "*.png")))
    if rc != 0 or not pictures:
        print(f"{name}: FAIL (exit {rc}, {len(pictures)} pictures; {out}/log.txt)")
        return False
    first = spot["from"]
    counts = [decal_pixels(p, spot["colour"]) for p in pictures]
    bad = []
    for i in range(first + 3, len(counts) - 3):
        if counts[i] * 4 < max(counts[i - 3], 1) and counts[i] * 4 < max(counts[i + 3], 1):
            bad.append(os.path.basename(pictures[i]))
    seen = sum(1 for c in counts[first:] if c > 0)
    if bad:
        print(f"{name}: FAIL: the decal vanished in {len(bad)} of {len(counts) - first} pictures: {' '.join(bad[:12])}")
        return False
    print(f"{name}: ok ({len(counts) - first} pictures, the decal in {seen}, never lost)")
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--disc", default=os.environ.get("ST_DISC"))
    ap.add_argument("--saves", default=os.environ.get("ST_ZSPOTS"))
    ap.add_argument("--keep", help="keep the pictures and logs here (default: a temporary folder)")
    ap.add_argument("spots", nargs="*")
    args = ap.parse_args()
    if not args.disc or not args.saves:
        ap.error("--disc (or ST_DISC) and --saves (or ST_ZSPOTS) are needed")
    names = args.spots or sorted(SPOTS)
    root = args.keep or tempfile.mkdtemp(prefix="zspots_")
    results = [run_spot(n, SPOTS[n], args, os.path.join(root, n)) for n in names]
    if not args.keep:
        print(f"(pictures in {root})")
    return 1 if any(r is False for r in results) else 0


if __name__ == "__main__":
    sys.exit(main())
