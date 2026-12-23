# SPDX-License-Identifier: GPL-3.0-or-later
import json
import pathlib

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE / "fixtures"


def dump(name, doc):
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / name).write_text(json.dumps(doc, indent=2) + "\n")


def settings():
    return {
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


def bypass_fixture():
    return {
        "format": 1,
        "name": "T17 BYPASS",
        "settings": settings(),
        "modules": [
            {"id": 1, "type": "audio_in", "density": "min", "pos": [40, 80]},
            {"id": 2, "type": "vca", "density": "exp", "pos": [280, 80], "params": {"gain": 0.5}},
            {"id": 3, "type": "audio_out", "density": "min", "pos": [520, 80], "params": {"gain": 0.0}},
            {"id": 4, "type": "drive", "density": "exp", "pos": [280, 320],
             "params": {"drive": 6.0, "bias": 0.0, "level": 0.8, "mix": 1.0}},
        ],
        "cables": [
            {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "in"}, "amount": 1.0},
            {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}, "amount": 1.0},
        ],
        "exposed": [
            {"module": 2, "param": "gain", "label": "LEVEL", "slot": 0, "group": "LEVEL",
             "widget": "knob", "curve": "LINEAR", "visible": True},
        ],
    }


dump("bypass.json", bypass_fixture())
