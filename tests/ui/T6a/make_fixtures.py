#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later

import json
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = HERE / "fixtures"


def real_module_types():
    names = sorted(p.name for p in (ROOT / "modules").iterdir() if p.is_dir() and any(p.glob("*.h")))
    return names + ["audio_in", "audio_out"]


def dump(name, doc):
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / name).write_text(json.dumps(doc, indent=2) + "\n")


def commands_fixture():
    table_a = {"format": 1, "name": "A", "shape": "sin", "modes": [{"ratio": 1, "gain": 1, "t60": 4, "k": 1}]}
    table_b = {"format": 1, "name": "B", "shape": "sin", "modes": [{"ratio": 2, "gain": 0.5, "t60": 2, "k": 2}]}
    return {
        "format": 1,
        "name": "T6A COMMANDS",
        "author": "PM Orchestra",
        "tags": ["t6a", "commands"],
        "notes": "Real Patch for command and undo tests.",
        "settings": {
            "polyphony": 16,
            "mono": True,
            "legato": True,
            "glide_time": 0.015,
            "note_priority": "low",
            "rate_class": "high",
            "block_size": 32,
            "seed": 987654321,
            "safety_limiter": False,
        },
        "modules": [
            {"id": 1, "type": "analog_osc", "label": "Main Osc", "density": "exp", "pos": [420, 120],
             "params": {"coarse": 3.0, "shape": 0.25, "pulse_width": 0.4, "unison": 2.0}},
            {"id": 2, "type": "envelope", "density": "cmp", "pos": [120, 360],
             "params": {"attack": 0.02, "decay": 0.25, "sustain": 0.4, "release": 0.5, "attack_curve": 0.25}},
            {"id": 3, "type": "vca", "density": "cmp", "pos": [640, 330], "params": {"gain": 0.25}},
            {"id": 4, "type": "filter", "density": "exp", "pos": [860, 120],
             "params": {"response": 6, "cutoff": 72.0, "resonance": 0.2, "gain": 6.0}},
            {"id": 5, "type": "voice_mix", "density": "min", "pos": [300, 600], "params": {"max_tail": 4.0}},
            {"id": 6, "type": "reverb", "density": "exp", "pos": [600, 620],
             "params": {"size": 0.6, "decay": 2.4, "mix": 0.35}},
            {"id": 7, "type": "audio_out", "density": "min", "pos": [950, 500], "params": {"gain": -1.0}},
            {"id": 8, "type": "modal", "bypass": True, "density": "cmp", "pos": [100, 40],
             "params": {"modes": 31, "pitch": 60.0, "decay": 1.5, "damping": 0.2, "position": 0.25},
             "data": {"table_a": table_a, "table_b": table_b}},
        ],
        "cables": [
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 3, "inlet": "in"}},
            {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "param": "gain"}, "amount": 0.5},
            {"from": {"module": 3, "outlet": "out"}, "to": {"module": 5, "inlet": "left"}},
            {"from": {"module": 5, "outlet": "left"}, "to": {"module": 6, "inlet": "left"}},
            {"from": {"module": 5, "outlet": "right"}, "to": {"module": 6, "inlet": "right"}},
            {"from": {"module": 6, "outlet": "left"}, "to": {"module": 7, "inlet": "left"}},
            {"from": {"module": 6, "outlet": "right"}, "to": {"module": 7, "inlet": "right"}},
        ],
        "exposed": [
            {"module": 4, "param": "cutoff", "label": "CUTOFF", "slot": 0, "group": "TIMBRE",
             "widget": "knob", "curve": "EXP", "visible": True},
            {"module": 6, "param": "mix", "label": "MIX", "slot": 3, "group": "SPACE",
             "widget": "vslider", "curve": "LOG", "visible": True},
            {"module": 3, "param": "gain", "label": "LEVEL", "slot": 5},
        ],
    }


def golden_fixture():
    return {
        "format": 1,
        "name": "T6A PLACEMENT",
        "settings": {
            "polyphony": 8,
            "mono": False,
            "legato": False,
            "glide_time": 0.0,
            "note_priority": "last",
            "rate_class": "normal",
            "block_size": 16,
            "seed": 0,
            "safety_limiter": True,
        },
        "modules": [
            {"id": 1, "type": "vca", "density": "min", "pos": [520, 120]},
            {"id": 2, "type": "voice_mix", "density": "min", "pos": [140, 360], "params": {"max_tail": 3.0}},
            {"id": 3, "type": "reverb", "density": "min", "pos": [640, 380], "params": {"mix": 0.3}},
            {"id": 4, "type": "audio_out", "density": "min", "pos": [360, 440]},
        ],
        "cables": [
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "left"}},
            {"from": {"module": 2, "outlet": "left"}, "to": {"module": 3, "inlet": "left"}},
            {"from": {"module": 2, "outlet": "right"}, "to": {"module": 3, "inlet": "right"}},
            {"from": {"module": 3, "outlet": "left"}, "to": {"module": 4, "inlet": "left"}},
            {"from": {"module": 3, "outlet": "right"}, "to": {"module": 4, "inlet": "right"}},
        ],
        "exposed": [],
    }


def stress_fixture():
    types = [t for t in real_module_types() if t not in ("audio_in", "audio_out")]
    modules = []
    for i in range(100):
        modules.append({"id": i + 1, "type": types[i % len(types)], "density": "min",
                        "pos": [56 + (i % 10) * 190, 56 + (i // 10) * 125]})
    return {
        "format": 1,
        "settings": {
            "polyphony": 8,
            "mono": False,
            "legato": False,
            "glide_time": 0.0,
            "note_priority": "last",
            "rate_class": "normal",
            "block_size": 16,
            "seed": 0,
            "safety_limiter": True,
        },
        "modules": modules,
        "cables": [],
        "exposed": [],
    }


def empty_fixture():
    return {
        "format": 1,
        "settings": {
            "polyphony": 8,
            "mono": False,
            "legato": False,
            "glide_time": 0.0,
            "note_priority": "last",
            "rate_class": "normal",
            "block_size": 16,
            "seed": 0,
            "safety_limiter": True,
        },
        "modules": [],
        "cables": [],
        "exposed": [],
    }


def legacy_fixture():
    return {
        "format": 1,
        "name": "LEGACY T6A",
        "future_patch": {"keep": [1, 2, 3]},
        "settings": {
            "polyphony": 4,
            "mono": False,
            "legato": False,
            "glide_time": 0.0,
            "note_priority": "last",
            "rate_class": "normal",
            "block_size": 16,
            "seed": 7,
            "safety_limiter": True,
            "future_setting": "kept",
        },
        "modules": [
            {"id": 1, "type": "vca", "density": "future-mode", "pos": [60, 80],
             "future_module": {"a": True}, "params": {"gain": 0.25, "future_param": 9}},
            {"id": 2, "type": "filter", "pos": [300, 80], "params": {"response": 0}},
        ],
        "cables": [
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "in"}, "future_cable": [1]},
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "param": "cutoff"}, "amount": 0.25},
        ],
        "exposed": [
            {"module": 2, "param": "cutoff", "label": "Brightness", "slot": 4,
             "future_exposed": {"x": 1}},
        ],
    }


def main():
    dump("commands.json", commands_fixture())
    dump("golden.json", golden_fixture())
    dump("stress100.json", stress_fixture())
    dump("legacy.json", legacy_fixture())
    dump("empty.json", empty_fixture())
    return 0


if __name__ == "__main__":
    sys.exit(main())
