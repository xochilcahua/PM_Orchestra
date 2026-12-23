#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later

import json
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[3]
OUT = HERE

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


def module_types():
    names = sorted(p.name for p in (ROOT / "modules").iterdir() if p.is_dir() and any(p.glob("*.h")))
    return names + ["audio_in", "audio_out"]


def patch(modules, cables=None, exposed=None):
    return {
        "format": 1,
        "settings": dict(SETTINGS),
        "modules": modules,
        "cables": cables or [],
        "exposed": exposed or [],
    }


def dump(name, doc):
    (OUT / name).write_text(json.dumps(doc, indent=2) + "\n")


def main():
    types = module_types()
    if len(types) != 27:
        raise SystemExit(f"expected 27 real Module types, found {len(types)}: {types}")

    dump("all27_exp.json", patch(
        [{"id": i + 1, "type": t, "density": "exp", "pos": [40 + (i % 5) * 360, 40 + (i // 5) * 900]}
         for i, t in enumerate(types)]))
    dump("all27_cmp.json", patch(
        [{"id": i + 1, "type": t, "density": "cmp", "pos": [40 + (i % 5) * 360, 40 + (i // 5) * 900]}
         for i, t in enumerate(types)]))
    dump("all27_min.json", patch(
        [{"id": i + 1, "type": t, "density": "min", "pos": [40 + (i % 5) * 360, 40 + (i // 5) * 900]}
         for i, t in enumerate(types)]))

    dump("small.json", patch(
        [
            {"id": 1, "type": "vca", "pos": [60, 80]},
            {"id": 2, "type": "drive", "params": {"drive": 6.0}, "pos": [280, 80]},
            {"id": 3, "type": "audio_out", "pos": [580, 90]},
        ],
        [
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "in"}},
            {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}},
        ]))

    dump("multi_density.json", patch(
        [
            {"id": 1, "type": "vca", "density": "exp", "pos": [40, 40]},
            {"id": 2, "type": "drive", "density": "cmp", "pos": [250, 40]},
            {"id": 3, "type": "filter", "params": {"response": 6}, "density": "exp", "pos": [540, 40]},
            {"id": 4, "type": "lfo", "density": "min", "pos": [40, 340]},
            {"id": 5, "type": "noise", "density": "cmp", "pos": [250, 340]},
        ],
        [
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "in"}},
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "param": "drive"}},
        ]))

    stress_types = ["vca", "filter", "drive", "analog_filter", "noise", "freq_shifter", "audio_in", "audio_out"]
    dump("stress100.json", patch(
        [{"id": i + 1, "type": stress_types[i % len(stress_types)], "density": "min",
          "pos": [56 + (i % 10) * 190, 56 + (i // 10) * 125]} for i in range(100)]))

    dump("bypass.json", patch(
        [
            {"id": 1, "type": "vca", "bypass": True, "pos": [60, 80]},
            {"id": 2, "type": "drive", "bypass": False, "pos": [280, 80]},
        ],
        [{"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "in"}}]))

    dump("label.json", patch([{"id": 1, "type": "vca", "label": "My VCA", "pos": [60, 80]}]))

    table_a = {"format": 1, "name": "A", "shape": "sin", "modes": [{"ratio": 1, "gain": 1, "t60": 4, "k": 1}]}
    table_b = {"format": 1, "name": "B", "shape": "sin", "modes": [{"ratio": 2, "gain": 0.5, "t60": 2, "k": 2}]}
    dump("modal_b.json", patch(
        [{"id": 1, "type": "modal", "data": {"table_a": table_a, "table_b": table_b}, "pos": [60, 80]}]))
    dump("modal_no_b.json", patch(
        [{"id": 1, "type": "modal", "data": {"table_a": table_a}, "pos": [60, 80]}]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
