#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import base64
import datetime
import json
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]

CLIPS = [
    ("A Patch rendered just now through the whole Engine", "LFO gate → Envelope → Analog Osc (Unison 3) → Analog Filter → VCA → Delay → Reverb Vast", None),
    ("Analog Osc", "Saw sweeping up in pitch", "evidence/19/analog_osc_saw_sweep.wav"),
    ("Wavetable", "Sweeping through the Frames of a wavetable", "evidence/22/frame_sweep.wav"),
    ("Operator", "Phase modulation, feedback 1 at 4x Quality", "evidence/20/operator_beta_1_4x.wav"),
    ("Analog Filter", "Diode ladder sweeping over a saw", "evidence/24/analog_diode_saw_sweep.wav"),
    ("Chorus", "Ensemble on a saw", "evidence/26/ensemble_saw.wav"),
    ("Phaser", "Saw through the Phaser", "evidence/27/phaser_saw_fb0.wav"),
    ("Frequency Shifter", "Feedback riser", "evidence/28/freqshift_feedback_riser.wav"),
    ("Delay", "Ping-pong on a pluck", "evidence/29/delay_pingpong_pluck.wav"),
    ("Reverb", "Vast model on a pluck", "evidence/44/vast_pluck.wav"),
]

SCREENS = [
    ("Patch bay with cables", "evidence/14/after-cables.png"),
    ("Control bay", "evidence/41/controlbay.png"),
    ("Patch bay menu", "evidence/41/patchbay-menu.png"),
    ("Three boxes (golden image)", "evidence/11/three-boxes.png"),
]


def data_uri(path, mime):
    return f"data:{mime};base64," + base64.b64encode(pathlib.Path(path).read_bytes()).decode()


def analyse(tools, wav, tmp):
    js, png = tmp / (wav.stem + ".json"), tmp / (wav.stem + ".png")
    subprocess.run([str(tools / "pmo-analyze"), str(wav), "--json", str(js), "--spectrogram", str(png)], check=True, capture_output=True)
    ch = json.loads(js.read_text())["channels"]
    bad = sum(c["nan_count"] + c["pos_inf_count"] + c["neg_inf_count"] for c in ch)
    peak = max(c["peak"] for c in ch)
    return png, f"peak {peak:.2f} · invalid samples {bad}"


def compress(wav, tmp):
    out = tmp / (wav.stem + ".m4a")
    subprocess.run(["afconvert", "-f", "m4af", "-d", "aac", "-b", "160000", str(wav), str(out)], check=True, capture_output=True)
    return out


def main():
    build = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build/rel").resolve()
    out = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else ROOT / "build/demo/index.html").resolve()
    tools = build / "tools"
    tmp = pathlib.Path(tempfile.mkdtemp())
    fresh = tmp / "engine_patch.wav"
    subprocess.run([str(tools / "pmo-render"), str(ROOT / "scripts/demo/synth_patch.json"), "--seconds", "8", "--rate", "48000",
                    "--seed", "1", "--tempo", "120", "--out", str(fresh)], check=True, capture_output=True)
    cards = []
    for title, note, rel in CLIPS:
        wav = fresh if rel is None else ROOT / rel
        if not wav.exists():
            continue
        png, stats = analyse(tools, wav, tmp)
        audio = data_uri(compress(wav, tmp), "audio/mp4")
        cards.append(f"<section><h2>{title}</h2><p>{note}<br><small>{stats}</small></p>"
                     f"<audio controls preload=none src='{audio}'></audio><img src='{data_uri(png, 'image/png')}'></section>")
    shots = "".join(f"<figure><img src='{data_uri(ROOT / p, 'image/png')}'><figcaption>{t}</figcaption></figure>"
                    for t, p in SCREENS if (ROOT / p).exists())
    stamp = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
    commit = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(f"""<!DOCTYPE html><html><head><meta charset=utf-8><title>PM Orchestra demo</title><style>
body{{font:15px/1.5 -apple-system,sans-serif;max-width:900px;margin:2em auto;padding:0 1em;background:#111;color:#eee}}
section{{margin:1.5em 0;padding-bottom:1em;border-bottom:1px solid #333}}h2{{margin:.2em 0}}small{{color:#9a9}}
audio{{width:100%}}img{{width:100%;border-radius:4px;margin-top:.5em}}figure{{margin:1em 0}}figcaption{{color:#aaa}}
</style></head><body><h1>PM Orchestra demo</h1><p>Built {stamp} from commit {commit}. The first clip is rendered now by the Engine;
the others are the evidence renders saved by each Module's tests. Each picture is a spectrogram: time left to right, pitch bottom to top.
"Invalid samples" counts NaN and infinite values.</p>{''.join(cards)}<h1>Interface screenshots</h1>{shots}</body></html>""")
    print(out)


main()
