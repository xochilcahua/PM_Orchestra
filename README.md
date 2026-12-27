# PM Orchestra

PM Orchestra is a modular synthesis plugin. It combines physical-modeling, classic synthesis, filter and effect algorithms as Modules in one CLAP-first plugin. Any Module Outlet can be cabled to any Inlet in the Patch Bay, and the Control Bay exposes the controls chosen for a Patch.

![PM Orchestra's Patch Bay in the plugin window](docs/images/patch-bay.png)

## Status

Version 1.5.0 is out for testing. It ships 67 Modules and 44 example Patches from `gallery/` (built in as Factory Presets).

The build produces CLAP, VST3, AUv2 and a standalone app on macOS, and CLAP, VST3 and a standalone app on Linux.

## Where to get it

Downloads for Mac (Apple Silicon) and Linux (x86-64) are on the [releases page](https://github.com/xochilcahua/PM_Orchestra/releases). There is no Windows download yet. Mac builds are not notarised. Patches saved in this version may not open in later versions.

See `docs/releases/1.5.0.md` for what changed since 1.0.0.

## Modules

The 67 Modules are arranged in 12 groups (full reference in `docs/modules.md`):

- **Physical modeling (5):** Blown, Modal, Particles, Strike, String.
- **Oscillators (5):** Additive, Analog Osc, Noise, Operator, Wavetable.
- **Filters (4):** Analog Filter, EQ, Filter, One Pole.
- **Effects (8):** Chorus, Comb, Compressor, Delay, Drive, Frequency Shifter, Phaser, Reverb.
- **Modulation (10):** ADSR, Follower, Hold, LFO, Quantizer, Random, Segments, Slew, Table, Values.
- **Voices and I/O (7):** Audio In, Audio Out, Crossfade, Mid/Side, Note In, Pan, Voice Mix.
- **Utilities (2):** Mixer, VCA.
- **Math (8):** Accumulate, Convert, Curve, Expression, Function, Math, Range, Statistics.
- **Logic (6):** Chance, Compare, Edge, Logic, Route, Select.
- **Clock (9):** Clock, Counter, Divider, Gate Delay, Gate Length, Rhythm, Sequencer, Timer, Transport.
- **MIDI (1):** CC In.
- **Looking (2):** Meter, Scope.

## Build and test

The build uses CMake 3.28 or later, a C++20 compiler, Python 3 and Ninja. CMake fetches the pinned dependencies.

On macOS, use the Xcode developer directory so the standalone app can compile its menu:

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
cmake -S . -B build/oc -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/oc
ctest --test-dir build/oc --output-on-failure
```

On Linux, install Ninja, a C++20 compiler and the plugin shell packages listed in `.github/workflows/ci.yml` (X11, GL and ALSA headers), then run:

```sh
cmake -S . -B build/oc -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/oc
ctest --test-dir build/oc --output-on-failure
```

## Documentation

- `CONTEXT.md`: the glossary of project terms.
- `docs/adr/`: architecture decisions.
- `docs/modules.md`: reference for all Modules, with their Inlets, Outlets, Parameters and Choices.
- `docs/modules/`: design notes for most of them.
- `docs/module-interface.md`, `docs/core-api.md`, `docs/tools.md`: contracts for Module authors, the Engine and the tools.
- `docs/releases/`: release notes.
- `evidence/`: test logs, renders, spectrograms and screenshots.

## How this code is made

Most of the code is written by AI agents under human direction. Work is covered by tests and checked by independent audits before it is merged.

## Licence

PM Orchestra is licensed under GPL-3.0-or-later; see `LICENSE`. Third-party sources, licences and where they are used are listed in `THIRD_PARTY.md`.
