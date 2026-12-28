#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import struct
import sys
import wave

RATE = 48000
FRAMES = int(4.6 * RATE)
CHORD = (82.41, 123.47, 164.81, 207.65, 246.94, 329.63)
RIFF = ((2.3, 82.41), (2.6, 98.0), (2.9, 110.0), (3.2, 164.81), (3.5, 146.83), (3.8, 110.0), (4.1, 82.41))
KICKS = (2.3, 2.9, 3.5, 4.1)
SNARES = (2.6, 3.2, 3.8)


class Noise:
    def __init__(self, seed):
        self.state = seed

    def next(self):
        self.state = (self.state * 1103515245 + 12345) & 0x7FFFFFFF
        return self.state / 0x40000000 - 1.0


def add_string(out, start, freq, level, seconds, seed):
    noise = Noise(seed)
    exact = RATE / freq - 0.5
    length = int(exact)
    part = exact - length
    line = [noise.next() for _ in range(length + 1)]
    for _ in range(2):
        line = [0.5 * (line[i] + line[i - 1]) for i in range(len(line))]
    first = int(start * RATE)
    last = min(FRAMES, first + int(seconds * RATE))
    at = 0
    before = 0.0
    for n in range(first, last):
        size = length + 1
        now = line[at]
        after = line[(at + 1) % size]
        read = now * (1.0 - part) + after * part
        line[at] = 0.997 * (0.5 * (read + before))
        before = read
        out[n] += level * now * min(1.0, (last - n) / 480.0)
        at = (at + 1) % size


def add_kick(out, start):
    first = int(start * RATE)
    x, y, level = 0.0, 1.0, 0.5
    for n in range(first, min(FRAMES, first + int(0.25 * RATE))):
        turn = 6.2831853 * (48.0 + 140.0 * level * level) / RATE
        x += turn * y
        y -= turn * x
        out[n] += level * x
        level *= 0.99975


def add_snare(out, start, seed):
    noise = Noise(seed)
    first = int(start * RATE)
    level, before = 0.28, 0.0
    for n in range(first, min(FRAMES, first + int(0.16 * RATE))):
        now = noise.next()
        out[n] += level * (now - 0.6 * before)
        before = now
        level *= 0.9994


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: make_input.py out.wav")
    out = [0.0] * FRAMES
    for i, freq in enumerate(CHORD):
        add_string(out, 0.02 + 0.018 * i, freq, 0.3, 2.25, 100 + i)
    for i, (start, freq) in enumerate(RIFF):
        add_string(out, start, freq, 0.5, 0.29 if i < len(RIFF) - 1 else 0.5, 200 + i)
    for start in KICKS:
        add_kick(out, start)
    for i, start in enumerate(SNARES):
        add_snare(out, start, 300 + i)
    peak = max(abs(v) for v in out)
    samples = [int(round(0.7 * v / peak * 32767.0)) for v in out]
    with wave.open(sys.argv[1], "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes(struct.pack("<" + "h" * len(samples), *samples))


main()
