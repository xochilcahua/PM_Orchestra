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


def patch(modules, cables=None):
    return {
        "format": 1,
        "settings": dict(SETTINGS),
        "modules": modules,
        "cables": cables or [],
        "exposed": [],
    }


def cable(from_module, outlet, to_module, inlet=None, param=None):
    target = {"module": to_module}
    if inlet is not None:
        target["inlet"] = inlet
    if param is not None:
        target["param"] = param
    return {"from": {"module": from_module, "outlet": outlet}, "to": target}


def dump(name, doc):
    (OUT / name).write_text(json.dumps(doc, indent=2) + "\n")


def main():
    types = module_types()
    if len(types) != 27:
        raise SystemExit(f"expected 27 real Module types, found {len(types)}: {types}")

    dump("interaction.json", patch([
        {"id": 1, "type": "lfo", "density": "min", "pos": [40, 60]},
        {"id": 2, "type": "vca", "density": "min", "pos": [260, 60]},
        {"id": 3, "type": "drive", "density": "min", "pos": [480, 60]},
        {"id": 4, "type": "filter", "density": "min", "pos": [260, 300]},
    ]))

    dump("crossing_feedback.json", patch([
        {"id": 1, "type": "vca", "density": "min", "pos": [60, 80]},
        {"id": 2, "type": "drive", "density": "min", "pos": [340, 80]},
        {"id": 3, "type": "filter", "density": "min", "pos": [620, 80]},
        {"id": 4, "type": "lfo", "density": "min", "pos": [60, 320]},
        {"id": 5, "type": "noise", "density": "min", "pos": [380, 320]},
        {"id": 6, "type": "audio_out", "density": "min", "pos": [620, 320]},
    ], [
        cable(1, "out", 2, "in"),
        cable(2, "out", 3, "in"),
        cable(1, "out", 2, param="drive"),
        cable(5, "out", 6, "left"),
        cable(2, "out", 1, "in"),
        cable(4, "out", 1, param="gain"),
        cable(2, "out", 6, param="gain"),
    ]))

    dump("amount.json", patch([
        {"id": 1, "type": "lfo", "density": "min", "pos": [60, 80]},
        {"id": 2, "type": "vca", "density": "min", "pos": [300, 80]},
    ], [
        cable(1, "out", 2, "in"),
        cable(1, "out", 2, param="gain"),
    ]))

    stress_types = ["vca", "drive", "analog_filter", "filter"]
    modules = []
    for i in range(100):
        modules.append({
            "id": i + 1,
            "type": stress_types[i % len(stress_types)],
            "density": "min",
            "pos": [56 + (i % 10) * 190, 56 + (i // 10) * 125],
        })
    pairs = []
    for c in range(10):
        for d in range(c + 1, 10):
            pairs.append((c, d))
    cables = []
    for row in range(10):
        for c, d in pairs[:20]:
            cables.append(cable(row * 10 + c + 1, "out", row * 10 + d + 1, "in"))
    if len(cables) != 200:
        raise SystemExit(f"expected 200 stress cables, found {len(cables)}")
    dump("stress100_200.json", patch(modules, cables))
    return 0


if __name__ == "__main__":
    sys.exit(main())
