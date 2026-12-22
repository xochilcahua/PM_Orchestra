#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generates the synthetic WAVs for the round-2 CLI checks of ticket #8 (48 kHz, mono, 32-bit float).
Every signal is analytic, so tests/acceptance/t8_check.sh knows the right answers.
Usage: make_t8_signals.py OUTDIR
  weak.wav      110 Hz harmonic tone, fundamental 40 dB below the 220 Hz partial (2 s)
  fast.wav      440 Hz amp 0.5 T60 5 s, plus 1000 Hz amp 0.1 (-20 dB) T60 0.1 s (5 s)
  steady.wav    440 Hz sine, amplitude 0.5, 3 s
  twostage.wav  440 Hz: amp 0.5 T60 0.5 s plus amp 0.002 T60 5 s, same phase (12 s)
  short.wav     0.1 s of 55 Hz (0.5) plus a -40 dB tone at 2.35 x 55 Hz
  nonfinite.wav 440 Hz sine, 1 s, with a NaN at sample 50
  noise10.wav   10 s of white noise (uniform +-0.5, fixed seed)
"""
import math, os, random, struct, sys

SR = 48000
LN1000 = math.log(1000.0)


def write(path, samples):
    data = b"".join(struct.pack("<f", v) for v in samples)
    hdr = b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVE"
    hdr += b"fmt " + struct.pack("<IHHIIHH", 16, 3, 1, SR, SR * 4, 4, 32)
    hdr += b"data" + struct.pack("<I", len(data))
    with open(path, "wb") as f:
        f.write(hdr + data)


def render(parts, seconds):
    out = []
    for i in range(round(SR * seconds)):
        t = i / SR
        s = 0.0
        for hz, amp, ph, t60 in parts:
            env = amp * math.exp(-t * LN1000 / t60) if t60 > 0 else amp
            s += env * math.sin(2 * math.pi * hz * t + ph)
        out.append(s)
    return out


d = sys.argv[1]
os.makedirs(d, exist_ok=True)
a40 = 0.2 * 10 ** (-40 / 20)
write(f"{d}/weak.wav", render([(110, a40, 0.0, 0), (220, .2, 1.0, 0), (330, .2, 2.0, 0), (440, .1, 0.3, 0)], 2.0))
write(f"{d}/fast.wav", render([(440, .5, 0.0, 5.0), (1000, .1, 0.7, 0.1)], 5.0))
write(f"{d}/steady.wav", render([(440, .5, 0.0, 0)], 3.0))
write(f"{d}/twostage.wav", render([(440, .5, 0.0, 0.5), (440, .002, 0.0, 5.0)], 12.0))
write(f"{d}/short.wav", render([(55, .5, 0.0, 0), (55 * 2.35, .005, 1.0, 0)], 0.1))
nf = render([(440, .5, 0.0, 0)], 1.0)
nf[50] = float("nan")
write(f"{d}/nonfinite.wav", nf)
rng = random.Random(8)
write(f"{d}/noise10.wav", [rng.uniform(-.5, .5) for _ in range(SR * 10)])
