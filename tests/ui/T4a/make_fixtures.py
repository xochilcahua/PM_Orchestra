#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later

import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent
OUT = ROOT / "fixtures"

SETTINGS = {
    "polyphony": 8,
    "mono": False,
    "legato": False,
    "glide_time": 0.0,
    "note_priority": "last",
    "rate_class": "normal",
    "block_size": 16,
    "seed": 0,
    "safety_limiter": True,
}


def dump(path, doc):
    path.write_text(json.dumps(doc, indent=2) + "\n")


def empty():
    return {
        "format": 1,
        "settings": dict(SETTINGS),
        "modules": [],
        "cables": [],
        "exposed": [],
    }


def small():
    return {
        "format": 1,
        "settings": dict(SETTINGS),
        "modules": [
            {"id": 1, "type": "vca", "pos": [60, 80]},
            {"id": 2, "type": "drive", "params": {"drive": 6.0}, "pos": [280, 80]},
            {"id": 3, "type": "audio_out", "pos": [580, 90]},
        ],
        "cables": [
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "in"}},
            {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}},
        ],
        "exposed": [],
    }


STRESS_TYPES = ["vca", "filter", "drive", "analog_filter", "noise", "freq_shifter", "audio_in", "audio_out"]


def stress():
    modules = []
    for i in range(100):
        col = i % 10
        row = i // 10
        modules.append({
            "id": i + 1,
            "type": STRESS_TYPES[i % len(STRESS_TYPES)],
            "density": "min",
            "pos": [56 + col * 190, 56 + row * 125],
        })
    return {
        "format": 1,
        "settings": dict(SETTINGS),
        "modules": modules,
        "cables": [],
        "exposed": [],
    }


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    dump(OUT / "empty.json", empty())
    dump(OUT / "small.json", small())
    dump(OUT / "stress100.json", stress())
    return 0


if __name__ == "__main__":
    sys.exit(main())
