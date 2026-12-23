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


def dump(name, doc):
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / name).write_text(json.dumps(doc, indent=2) + "\n")


def inspector_patch():
    return {
        "format": 1,
        "name": "INSPECTOR FIXTURE",
        "settings": dict(SETTINGS),
        "modules": [
            {"id": 1, "type": "analog_filter", "params": {"model": 1, "cutoff": 84, "resonance": 0.35, "drive": 0.2}, "pos": [80, 80]},
            {"id": 2, "type": "lfo", "label": "LFO 1", "params": {"shape": 2, "rate": 2.5, "sync": 1, "division": 5, "phase_offset": 0.25}, "pos": [300, 80]},
            {"id": 3, "type": "drive", "params": {"model": 0, "drive": 6, "bias": 0, "crush": 8, "level": 1}, "pos": [520, 80]},
            {"id": 4, "type": "strike", "params": {"model": 0, "hardness": 69, "velocity_to_hardness": 0, "length": 0.01, "level": 1}, "pos": [740, 80]},
            {"id": 5, "type": "modal", "params": {"modes": 31, "pitch": 69, "decay": 1, "damping": 0, "tone": 0, "stretch": 0, "position": 0.015, "width": 0, "b_ratio": 1, "coupling": 0}, "pos": [80, 260]},
            {"id": 6, "type": "wavetable", "label": "WT", "params": {"frame": 0, "warp_model": 0, "warp_amount": 0, "quality": 0, "coarse": 0, "fine": 0, "unison": 1, "detune": 0}, "pos": [300, 260]},
            {"id": 7, "type": "filter", "params": {"response": 0, "slope": 0, "cutoff": 69, "resonance": 0, "gain": 0}, "pos": [520, 260]},
            {"id": 8, "type": "envelope", "label": "ENV", "params": {"delay": 0, "attack": 0.01, "decay": 0.1, "sustain": 0.5, "release": 0.2, "attack_curve": 0, "decay_curve": 0, "release_curve": 0, "velocity_amount": 1}, "pos": [740, 260]},
            {"id": 9, "type": "eq", "params": {"low_freq": 43.35, "low_gain": 0, "bell1_freq": 62.9, "bell1_gain": 0, "bell1_q": 1, "bell2_freq": 102.2, "bell2_gain": 0, "bell2_q": 1, "high_freq": 119.2, "high_gain": 0}, "pos": [80, 440]},
            {"id": 10, "type": "compressor", "params": {"bands": 0}, "pos": [300, 440]},
            {"id": 11, "type": "additive", "params": {"model": 0, "centroid": 0.5, "slope": 0.5, "bumps": 0, "harmonics": 24, "coarse": 0, "fine": 0}, "pos": [520, 440]},
            {"id": 12, "type": "audio_out", "params": {"gain": 0}, "pos": [740, 440]},
        ],
        "cables": [
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 3, "inlet": "in"}, "amount": 1.0},
            {"from": {"module": 2, "outlet": "out"}, "to": {"module": 1, "param": "cutoff"}, "amount": 0.25},
            {"from": {"module": 3, "outlet": "out"}, "to": {"module": 1, "inlet": "in"}, "amount": 1.0},
            {"from": {"module": 4, "outlet": "out"}, "to": {"module": 5, "inlet": "in"}, "amount": 1.0},
        ],
        "exposed": [
            {"module": 1, "param": "cutoff", "label": "CUTOFF", "slot": 0, "group": "TIMBRE", "widget": "knob", "curve": "EXP", "visible": True},
            {"module": 2, "param": "rate", "label": "RATE", "slot": 1, "group": "MOD", "widget": "tick", "curve": "LOG", "visible": False},
            {"module": 3, "param": "drive", "label": "DRIVE", "slot": 2},
            {"module": 5, "param": "modes", "label": "MODES", "slot": 7},
            {"module": 8, "param": "attack", "label": "ATTACK", "slot": 8, "widget": "touchpad", "curve": "SCURVE"},
        ],
    }


def old_patch():
    return {
        "format": 1,
        "settings": dict(SETTINGS),
        "modules": [
            {"id": 1, "type": "analog_filter", "params": {"model": 0, "cutoff": 69, "resonance": 0, "drive": 0}, "pos": [60, 80]},
            {"id": 2, "type": "envelope", "params": {"delay": 0, "attack": 0.01, "decay": 0.1, "sustain": 0.5, "release": 0.2, "attack_curve": 0, "decay_curve": 0, "release_curve": 0, "velocity_amount": 1}, "pos": [280, 80]},
            {"id": 3, "type": "audio_out", "params": {"gain": 0}, "pos": [500, 80]},
        ],
        "cables": [
            {"from": {"module": 1, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}, "amount": 1.0},
            {"from": {"module": 2, "outlet": "out"}, "to": {"module": 1, "param": "cutoff"}, "amount": 0.5},
        ],
        "exposed": [
            {"module": 1, "param": "cutoff", "label": "Brightness", "slot": 4},
        ],
    }


def full64():
    modules = []
    exposed = []
    params = ["model", "cutoff", "resonance", "drive"]
    labels = ["MODEL", "CUTOFF", "RESONANCE", "DRIVE"]
    slot = 0
    for i in range(16):
        mid = i + 1
        modules.append({"id": mid, "type": "analog_filter", "pos": [60 + (i % 8) * 200, 60 + (i // 8) * 200]})
        for p, label in zip(params, labels):
            exposed.append({"module": mid, "param": p, "label": label, "slot": slot})
            slot += 1
    modules.append({"id": 17, "type": "vca", "pos": [60, 460]})
    return {
        "format": 1,
        "settings": dict(SETTINGS),
        "modules": modules,
        "cables": [],
        "exposed": exposed,
    }


def main():
    dump("inspector_patch.json", inspector_patch())
    dump("old_patch.json", old_patch())
    dump("full64.json", full64())
    return 0


if __name__ == "__main__":
    sys.exit(main())
