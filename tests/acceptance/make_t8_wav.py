#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generates the synthetic evidence WAV for ticket #8 (48 kHz, mono, 32-bit float).

Content (all analytic, so tests/acceptance/t8_check.sh knows the right answers):
  samples 0..999       exactly zero
  from sample 1000     440 Hz sine, amplitude 0.5, phase 0, plus 1320 Hz at amplitude 0.05
                       (-20 dB relative) decaying with T60 = 1.0 s, 2.0 s long in total.
Usage: make_t8_wav.py OUT.wav
"""
import math
import struct
import sys

SR = 48000
LEAD = 1000
N = SR * 2
LN1000 = math.log(1000.0)

samples = []
for i in range(LEAD + N):
    if i < LEAD:
        samples.append(0.0)
        continue
    t = (i - LEAD) / SR
    v = 0.5 * math.sin(2 * math.pi * 440.0 * t)
    v += 0.05 * math.exp(-t * LN1000 / 1.0) * math.sin(2 * math.pi * 1320.0 * t)
    samples.append(v)

data = b"".join(struct.pack("<f", v) for v in samples)
hdr = b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVE"
hdr += b"fmt " + struct.pack("<IHHIIHH", 16, 3, 1, SR, SR * 4, 4, 32)
hdr += b"data" + struct.pack("<I", len(data))
with open(sys.argv[1], "wb") as f:
    f.write(hdr + data)
