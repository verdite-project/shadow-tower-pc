#!/usr/bin/env python3
"""Compares the SPU event traces of PCSX-Redux (spu_trace.lua) and the port (--spu-trace), and
optionally their sound output (docs/AUDIO.md, "Verification").

usage: spu_compare.py <retail spu.trace> <port spu.trace> [--audio <retail sdlaudio.raw> <port audio.wav>]

Events: SsUtKeyOn (U, with the voice it returned), SsUtKeyOff (f), SsUtKeyOffV (F), and what libsnd's
flush wrote: key-off masks (O) and key-ons with the voice's registers (K). Both traces are put on
the vblank clock of their first main-loop frame (the first FR line; events before it are compared
without their vblank); with the timing replay
(--timing) the two clocks are the PS1's, so every event should land on the same vblank and frame.

--audio compares the waveforms (numpy): the retail raw dump is PCSX-Redux's SDL output (32-bit
float stereo, 44,100 Hz, as SDL's disk driver writes it), which is not on the game's clock; it is aligned
to the port's dump by cross-correlating their RMS envelopes, then compared per 100 ms window (RMS,
the correlation of the envelopes and of the band spectra).
"""
import sys

VERBOSE = '-v' in sys.argv


def load(path):
    events, v0, sessions = [], None, 0
    for line in open(path):
        parts = line.split()
        if len(parts) < 3 or parts[0].startswith('#'):
            continue
        vb, frames, kind = int(parts[0]), int(parts[1]), parts[2]
        if kind == 'FR':
            if v0 is None and frames == 1:
                v0 = vb
            continue
        events.append((vb, frames, kind, ' '.join(parts[3:])))
    if v0 is None:
        v0 = 0
    # before the first main-loop frame (ST.EXE's start) only the order counts: the port does not
    # replay PCSX-Redux's clock through the load before the first frame the same way
    return [(vb - v0 if fr > 0 else None, fr, k, rest) for vb, fr, k, rest in events]


def compare_events(r, p):
    print(f'events: retail {len(r)}, port {len(p)}')
    kinds = sorted(set(e[2] for e in r) | set(e[2] for e in p))
    for k in kinds:
        print(f'  {k}: retail {sum(1 for e in r if e[2] == k)}, port {sum(1 for e in p if e[2] == k)}')
    n = min(len(r), len(p))
    # the main-loop frame count is informational: the port counts a frame hook call where the
    # retail breakpoint may not (loops of their own); the vblank is the clock that must match
    frames_differ = sum(1 for i in range(n) if r[i][1] != p[i][1])
    if frames_differ:
        print(f'  ({frames_differ} events carry a different main-loop frame count; compared on vblanks)')
    r = [(e[0], e[2], e[3]) for e in r]
    p = [(e[0], e[2], e[3]) for e in p]
    same = 0
    first = None
    for i in range(n):
        if r[i] == p[i]:
            same += 1
        elif first is None:
            first = i
    if first is None and len(r) == len(p):
        print(f'MATCH: all {n} events identical (vblank, event, voice, registers)')
        return True
    print(f'{same} of {n} events identical; first difference at event {first}:')
    at = first if first is not None else n
    for i in range(max(0, at - 3), min(n, at + 4)):
        mark = '  ' if r[i] == p[i] else '!!'
        print(f' {mark} retail {r[i]}')
        print(f' {mark} port   {p[i]}')
    # the timeline alone: the same events on the same vblanks, ignoring registers
    tr = [(e[0], e[1], e[2].split(' = ')[0] if e[1] == 'U' else e[2].split()[0] if e[2] else '') for e in r]
    tp = [(e[0], e[1], e[2].split(' = ')[0] if e[1] == 'U' else e[2].split()[0] if e[2] else '') for e in p]
    print('timeline (vblank, event, call arguments or voice):', 'identical' if tr == tp else 'differs')
    return False


def compare_audio(raw_path, wav_path):
    import wave
    import numpy as np

    with wave.open(wav_path) as w:
        port = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2').reshape(-1, 2).astype(np.float64)
    retail = np.fromfile(raw_path, dtype='<f4').astype(np.float64) * 32768
    retail = retail[: len(retail) // 2 * 2].reshape(-1, 2).astype(np.float64)
    win = 4410  # 100 ms

    def env(x):
        n = len(x) // win
        return np.sqrt((x[: n * win] ** 2).mean(axis=1).reshape(n, win).mean(axis=1))

    er, ep = env(retail), env(port)
    print(f'audio: retail {len(retail) / 44100:.1f} s, port {len(port) / 44100:.1f} s; '
          f'RMS retail {np.sqrt((retail ** 2).mean()):.0f}, port {np.sqrt((port ** 2).mean()):.0f}')
    if er.max() == 0 or ep.max() == 0:
        print('audio: one side is silent')
        return
    # coarse alignment on the envelopes, then fine on the samples around the loudest onset
    def overlap(k):
        rs, ps = max(0, k), max(0, -k)
        n = min(len(er) - rs, len(ep) - ps)
        return er[rs: rs + n], ep[ps: ps + n]

    best, lag = -2, 0
    for k in range(-len(ep) + 20, len(er) - 20):
        a, b = overlap(k)
        if len(a) < 20 or a.std() == 0 or b.std() == 0:
            continue
        c = np.corrcoef(a, b)[0, 1]
        if c > best:
            best, lag = c, k
    print(f'audio: envelope alignment {lag * 0.1:+.1f} s (retail later), envelope correlation {best:.3f}')
    a, b = overlap(lag)
    loud = (a > a.max() * 0.05) | (b > b.max() * 0.05)
    if loud.any():
        ratio = np.median(b[loud] / np.maximum(a[loud], 1))
        print(f'audio: loud windows {loud.sum()}, port/retail RMS ratio (median) {ratio:.3f} '
              f'({20 * np.log10(max(ratio, 1e-9)):+.2f} dB)')
    # band spectra (1/3 octave-ish) over the aligned part
    off_r, off_p = max(0, lag) * win, max(0, -lag) * win
    n = min(len(retail) - off_r, len(port) - off_p, len(a) * win)
    xr = retail[off_r: off_r + n].mean(axis=1)
    xp = port[off_p: off_p + n].mean(axis=1)
    fr, fp = np.abs(np.fft.rfft(xr)) ** 2, np.abs(np.fft.rfft(xp)) ** 2
    freqs = np.fft.rfftfreq(n, 1 / 44100)
    edges = [50 * 2 ** (i / 3) for i in range(28)]
    br = np.array([fr[(freqs >= lo) & (freqs < hi)].sum() for lo, hi in zip(edges, edges[1:])])
    bp = np.array([fp[(freqs >= lo) & (freqs < hi)].sum() for lo, hi in zip(edges, edges[1:])])
    lr, lp = 10 * np.log10(br / br.sum() + 1e-12), 10 * np.log10(bp / bp.sum() + 1e-12)
    for lo, d_r, d_p in zip(edges, lr, lp):
        if VERBOSE:
            print(f'    {lo:7.0f} Hz  retail {d_r:6.1f} dB  port {d_p:6.1f} dB')
    mid = [(lo >= 100 and lo < 10000) for lo in edges[:-1]]
    print(f'audio: 100 Hz..10 kHz bands: largest difference {np.max(np.abs(lr - lp)[mid]):.1f} dB')
    print(f'audio: band-spectrum correlation {np.corrcoef(lr, lp)[0, 1]:.3f} (dB per band, 50 Hz..20 kHz); '
          f'largest band difference {np.max(np.abs(lr - lp)):.1f} dB at {edges[int(np.argmax(np.abs(lr - lp)))]:.0f} Hz')


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__)
        return 2
    ok = compare_events(load(args[0]), load(args[1]))
    if '--audio' in args:
        i = args.index('--audio')
        compare_audio(args[i + 1], args[i + 2])
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
