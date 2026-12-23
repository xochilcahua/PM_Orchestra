#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import math
import struct
import sys
import wave

RATE = 48000
FRAMES = int(3.5 * RATE)
FREQ = 220.0


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: make_input.py out.wav")
    samples = []
    for i in range(FRAMES):
        t = i / RATE
        env = 0.8 * min(1.0, i / 240.0) * math.exp(-t / 1.35)
        value = 0.0
        for k in range(1, 9):
            value += math.sin(2.0 * math.pi * FREQ * k * t + 0.03 * k) / (k ** 1.25)
        value *= env / 1.55
        samples.append(int(round(max(-1.0, min(1.0, value)) * 32767.0)))
    with wave.open(sys.argv[1], "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(struct.pack("<" + "h" * len(samples), *samples))


main()
