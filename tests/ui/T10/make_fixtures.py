#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import json
import pathlib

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


def controls():
    return {
        "format": 1,
        "settings": dict(SETTINGS),
        "modules": [
            {
                "id": 1,
                "type": "envelope",
                "label": "Envelope 1",
                "params": {
                    "delay": 0.05,
                    "attack": 0.25,
                    "decay": 0.4,
                    "sustain": 0.55,
                    "release": 0.6,
                    "attack_curve": 0.5,
                    "decay_curve": -0.4,
                    "release_curve": 0.3,
                    "velocity_amount": 1.0,
                },
                "pos": [40, 40],
            },
            {
                "id": 2,
                "type": "lfo",
                "label": "LFO Free",
                "params": {
                    "shape": 0,
                    "rate": 2.5,
                    "sync": 0,
                    "division": 10,
                    "phase_offset": 0.0,
                },
                "pos": [360, 40],
            },
            {
                "id": 3,
                "type": "lfo",
                "label": "LFO Tempo",
                "params": {
                    "shape": 3,
                    "rate": 1.0,
                    "sync": 1,
                    "division": 13,
                    "phase_offset": 0.0,
                },
                "pos": [360, 280],
            },
        ],
        "cables": [],
        "exposed": [],
    }


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "controls.json").write_text(json.dumps(controls(), indent=2) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
