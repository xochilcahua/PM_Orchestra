# PM Orchestra

PM Orchestra is a modular synthesis plugin. It combines physical-modeling, classic synthesis, filter and effect algorithms as Modules in one CLAP-first plugin. Any Module Outlet can be cabled to any Inlet in the Patch Bay, and the Control Bay exposes the controls chosen for a Patch.

![PM Orchestra's Patch Bay in the plugin window](docs/images/patch-bay.png)

## Status

Version 1.0 is out for testing. Downloads for Mac (Apple Silicon) and Linux (x86-64) are on the [releases page](https://github.com/xochilcahua/PM_Orchestra/releases), with 14 example Patches from `gallery/`.

The build produces CLAP, VST3, AUv2 and a standalone app on macOS, and CLAP, VST3 and a standalone app on Linux. A Windows build comes after version 1.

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
- `evidence/`: test logs, renders, spectrograms and screenshots.

## How this code is made

Most of the code is written by AI agents under human direction. Work is covered by tests and checked by independent audits before it is merged.

## Licence

PM Orchestra is licensed under GPL-3.0-or-later; see `LICENSE`. Third-party sources, licences and where they are used are listed in `THIRD_PARTY.md`.
