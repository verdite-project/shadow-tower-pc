#!/usr/bin/env python3
"""Judder and snap measurements of a --picture-log (docs/M2_HIGHFPS.md), modelled on KF1's.

usage: judder.py PICTURE_LOG [--from VBLANK] [--to VBLANK]

For three signals, the camera's rotation (a turn: integrated from the rotation between pictures), the eye's travel (a walk) and the tagged creature's travel in
the world, per tick (the pictures drawn from one record) where the signal moves:
  - still:    pictures that show no motion (|step| under 1% of the tick's mean step): 11 of 12 at 240 Hz
              without interpolation (20 fps), none with it
  - backward: steps against the tick's direction
  - jumps:    steps over 1.5x the tick's mean step (the larger of the two ticks' at a tick boundary), and the
              largest ratio
and, over all pictures, the share drawn interpolated and the snaps. Prints one line per signal.
"""
import math
import sys


def load(path, lo, hi):
    rows = []
    with open(path) as f:
        for line in f:
            if line.startswith('#'):
                continue
            p = line.split()
            if len(p) < 19:
                continue
            vb = int(p[0])
            if vb < lo or vb > hi:
                continue
            r = {'vb': vb, 'ns': int(p[1]), 'rec': int(p[4]), 't': float(p[5]), 'on': p[7] == '1', 'snap': p[8] == '1'}
            r['eye'] = None if p[9] == '-' else (float(p[9]), float(p[10]), float(p[11]))
            r['yaw'] = None if p[12] == '-' else float(p[12])
            r['tag'] = None if p[14] == '-' else (int(p[13]), float(p[14]), float(p[15]), float(p[16]))
            r['q'] = None if len(p) < 23 or p[19] == '-' else tuple(float(x) for x in p[19:23])
            rows.append(r)
    return rows


def rotvec(a, b):
    """the rotation from quaternion a to b (b * conj(a)) as axis times angle, in degrees"""
    aw, ax, ay, az = a
    bw, bx, by, bz = b
    # b * conj(a)
    w = bw * aw + bx * ax + by * ay + bz * az
    x = -bw * ax + bx * aw - by * az + bz * ay
    y = -bw * ay + bx * az + by * aw - bz * ax
    z = -bw * az - bx * ay + by * ax + bz * aw
    if w < 0:
        w, x, y, z = -w, -x, -y, -z
    sn = math.sqrt(x * x + y * y + z * z)
    if sn < 1e-12:
        return (0.0, 0.0, 0.0)
    ang = 2.0 * math.atan2(sn, w) * 180.0 / math.pi
    return (x / sn * ang, y / sn * ang, z / sn * ang)


def signal(rows, kind):
    """per picture a position along the motion (None: absent); the camera's rotation is integrated from the
    rotation between consecutive pictures (a 3-vector in degrees)"""
    out = []
    if kind == 'rot':
        acc = None
        last = None
        for r in rows:
            q = r['q']
            if q is None:
                out.append(None)
                acc = None
                last = None
                continue
            if acc is None:
                acc = (0.0, 0.0, 0.0)
            else:
                d = rotvec(last, q)
                acc = (acc[0] + d[0], acc[1] + d[1], acc[2] + d[2])
            last = q
            out.append(acc)
        return out
    acc = 0.0
    last = None
    last_slot = None
    for r in rows:
        if kind == 'yaw':
            v = r['yaw']
            if v is None:
                out.append(None)
                last = None
                continue
            if last is not None:
                d = v - last
                d = (d + 180.0) % 360.0 - 180.0
                acc += d
            last = v
            out.append(acc)
        else:
            if kind == 'eye':
                v = r['eye']
                slot = 0
            else:
                v = r['tag'][1:] if r['tag'] else None
                slot = r['tag'][0] if r['tag'] else None
            if v is None or slot != last_slot:
                out.append(None)
                last = v
                last_slot = slot
                continue
            out.append(v)
            last = v
            last_slot = slot
    return out


VERBOSE = False


def same_way(a, b):
    if a is None:
        return False
    if isinstance(a, float):
        return a * b > 0
    return sum(x * y for x, y in zip(a, b)) > 0


def measure(rows, kind):
    """Per tick: the pictures drawn from one record (one pair of ticks). A tick moves when the signal changes across
    its own pictures; an interpolated picture then moves by an even step (the tick's motion over its interval).
    still: a picture of a moving tick that shows no motion; backward: a step against the tick's direction; jumps: a
    step over 1.5x the tick's mean step. The step into a moving tick from the last picture of the one before is
    checked too (backward; over 1.5x the larger of the two ticks' mean steps: the speed may change at a tick)."""
    sig = signal(rows, kind)
    n = len(sig)
    moving = still = back = jumps = 0
    worst = 0.0
    eps = 1e-3 if kind in ('yaw', 'rot') else 0.05
    i = 0
    prev_mean = 0.0
    prev_dirn = None

    def along(k, dirn):
        if kind == 'yaw':
            return (sig[k] - sig[k - 1]) * dirn
        return sum((sig[k][c] - sig[k - 1][c]) * dirn[c] for c in range(3))

    while i < n:
        j = i
        while j + 1 < n and rows[j + 1]['rec'] == rows[i]['rec']:
            j += 1
        ok = j > i and all(sig[k] is not None for k in range(i, j + 1)) and not any(rows[k]['snap'] for k in range(i, j + 1))
        mean = 0.0
        if ok:
            if kind == 'yaw':
                span = sig[j] - sig[i]
                length = abs(span)
                dirn = 1.0 if span >= 0 else -1.0
            else:
                d = [sig[j][c] - sig[i][c] for c in range(3)]
                length = math.sqrt(sum(x * x for x in d))
                dirn = [x / length for x in d] if length > 0 else [0.0, 0.0, 0.0]
            mean = length / (j - i)
            if mean > eps:
                first = i if i > 0 and sig[i - 1] is not None and not rows[i]['snap'] else i + 1
                for k in range(first, j + 1):
                    st = along(k, dirn)
                    lim = max(mean, prev_mean) if k == i else mean
                    moving += 1
                    bad = ''
                    if k > i and abs(st) < 0.01 * mean:
                        still += 1
                        bad = 'still'
                    elif st < -0.01 * mean and (k > i or same_way(prev_dirn, dirn)):
                        back += 1  # (at a tick boundary only when both ticks move the same way: not a reversal)
                        bad = 'backward'
                    if st > 1.5 * lim:
                        jumps += 1
                        bad = 'jump'
                    worst = max(worst, st / lim)
                    if bad and VERBOSE:
                        print('  %s %s at vblank %d (record %d, t %.3f): step %.4f, tick mean %.4f' %
                              (kind, bad, rows[k]['vb'], rows[k]['rec'], rows[k]['t'], st, mean))
            else:
                mean = 0.0
        prev_mean = mean
        prev_dirn = dirn if ok and mean > 0 else None
        i = j + 1
    return moving, still, back, jumps, worst


def still_window(rows, kind):
    """The share of pictures that show no motion while the signal moves across a window of one tick's pictures
    either side (the plan's "pictures with no motion while the camera turns"; works without interpolation too)"""
    sig = signal(rows, kind)
    n = len(sig)
    counts = {}
    for r in rows:
        counts[r['rec']] = counts.get(r['rec'], 0) + 1
    w = sorted(counts.values())[len(counts) // 2] if counts else 1
    eps = 1e-3 if kind in ('yaw', 'rot') else 0.05
    moving = still = 0
    for i in range(w, n - w):
        win = sig[i - w:i + w + 1]
        if any(x is None for x in win) or any(rows[k]['snap'] for k in range(i - w, i + w + 1)):
            continue
        if kind == 'yaw':
            first = abs(sig[i] - sig[i - w]) > eps and abs(sig[i + w] - sig[i]) > eps
            step = abs(sig[i] - sig[i - 1])
        else:
            def dist(a, b):
                return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))
            first = dist(sig[i], sig[i - w]) > eps and dist(sig[i + w], sig[i]) > eps
            step = dist(sig[i], sig[i - 1])
        if not first:
            continue
        moving += 1
        still += step < eps * 0.01
    return moving, still


def main():
    args = sys.argv[1:]
    lo, hi = 0, 1 << 40
    if '--from' in args:
        lo = int(args[args.index('--from') + 1])
    if '--to' in args:
        hi = int(args[args.index('--to') + 1])
    global VERBOSE
    VERBOSE = '-v' in args
    rows = load(args[0], lo, hi)
    if not rows:
        print('no pictures')
        return 1
    on = sum(1 for r in rows if r['on'])
    snaps = sum(1 for i in range(1, len(rows)) if rows[i]['snap'] and not rows[i - 1]['snap'])
    span = (rows[-1]['ns'] - rows[0]['ns']) / 1e9
    print('%d pictures over %.2f s (%.1f a second), %.1f%% interpolated, %d snaps' %
          (len(rows), span, (len(rows) - 1) / span if span > 0 else 0, 100.0 * on / len(rows), snaps))
    for kind, name in (('rot', 'camera turn'), ('eye', 'walk (eye)'), ('tag', 'creature')):
        moving, still, back, jumps, worst = measure(rows, kind)
        if moving == 0:
            wm, ws = still_window(rows, kind)
            if wm:
                print('%-12s: no tick moves within its pictures (not interpolated); still while moving (window) '
                      '%.1f%% of %d' % (name, 100.0 * ws / wm, wm))
            else:
                print('%-12s: not moving in this log' % name)
            continue
        wm, ws = still_window(rows, kind)
        print('%-12s: %6d moving pictures, still %5.1f%%, backward %d, jumps %d (largest step %.2fx the mean); '
              'still while moving (window) %.1f%% of %d' %
              (name, moving, 100.0 * still / moving, back, jumps, worst, 100.0 * ws / wm if wm else 0.0, wm))
    return 0


if __name__ == '__main__':
    sys.exit(main())
