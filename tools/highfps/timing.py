#!/usr/bin/env python3
"""Frame pacing of a --picture-log written with --realtime (or a window): docs/M2_HIGHFPS.md.

usage: timing.py PICTURE_LOG [--skip SECONDS]

The log's wall_ms is when each picture started (the host's clock), cost_ms how long it took to the GPU's finish.
Prints the pictures a second, the interval between picture starts (mean, standard deviation, median, 99th
percentile, max, the share within 1 ms of the median) and the cost per picture (mean, 99th percentile, max).
The first SECONDS (default 2) are skipped: the targets are allocated and the area loads there.
"""
import sys


def pct(v, p):
    if not v:
        return 0.0
    s = sorted(v)
    return s[min(len(s) - 1, int(p / 100.0 * len(s)))]


def main():
    args = sys.argv[1:]
    skip = 2.0
    if '--skip' in args:
        skip = float(args[args.index('--skip') + 1])
    wall, cost = [], []
    with open(args[0]) as f:
        for line in f:
            if line.startswith('#'):
                continue
            p = line.split()
            if len(p) < 5:
                continue
            wall.append(float(p[2]))
            cost.append(float(p[3]))
    if len(wall) < 3:
        print('too few pictures')
        return 1
    t0 = wall[0] + skip * 1000.0
    keep = [i for i in range(len(wall)) if wall[i] >= t0]
    w = [wall[i] for i in keep]
    c = [cost[i] for i in keep]
    iv = [w[i] - w[i - 1] for i in range(1, len(w))]
    if not iv:
        print('too few pictures after the skip')
        return 1
    mean = sum(iv) / len(iv)
    sd = (sum((x - mean) ** 2 for x in iv) / len(iv)) ** 0.5
    med = pct(iv, 50)
    within = sum(1 for x in iv if abs(x - med) <= 1.0) / len(iv)
    print('%d pictures over %.2f s: %.1f a second' % (len(w), (w[-1] - w[0]) / 1000.0, 1000.0 * (len(w) - 1) / (w[-1] - w[0])))
    print('interval: mean %.3f ms, sd %.3f, median %.3f, p99 %.3f, max %.3f; within 1 ms of the median %.2f%%' %
          (mean, sd, med, pct(iv, 99), max(iv), 100.0 * within))
    print('cost to the GPU finish: mean %.3f ms, p99 %.3f, max %.3f' % (sum(c) / len(c), pct(c, 99), max(c)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
