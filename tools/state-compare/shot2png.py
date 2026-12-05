"""Turns planner.lua's raw screenshots (<name>.shot) into PNGs, from the sizes in plan.log.
usage: shot2png.py <plan out dir>"""
import re
import sys
from pathlib import Path

from PIL import Image

out = Path(sys.argv[1])
for line in (out / "plan.log").read_text().splitlines():
    m = re.search(r" shot (\S+) (\d+) (\d+) (\S+)", line)
    if not m:
        continue
    name, w, h = m.group(1), int(m.group(2)), int(m.group(3))
    data = (out / f"{name}.shot").read_bytes()
    if len(data) == w * h * 3:
        img = Image.frombytes("RGB", (w, h), data)
    else:  # 15-bit BGR555
        img = Image.new("RGB", (w, h))
        px = img.load()
        for y in range(h):
            for x in range(w):
                o = (y * w + x) * 2
                v = data[o] | data[o + 1] << 8
                px[x, y] = ((v & 31) << 3, (v >> 5 & 31) << 3, (v >> 10 & 31) << 3)
    img.save(out / f"{name}.png")
