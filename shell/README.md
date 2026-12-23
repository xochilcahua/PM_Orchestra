# shell/

The CLAP plugin: a silent instrument (ticket #10) built as the static library `pmo_shell_impl`
and wrapped by clap-wrapper into CLAP, VST3, AUv2 and a standalone. No AUv3.

AUv2 identity (type `aumu`):

- AU subtype: `Pmor`
- AU manufacturer: `PmOA`

## Building on macOS

Full Xcode is required (the standalone compiles `MainMenu.xib` with `ibtool`). Without changing
`xcode-select`, use it per shell:

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
cmake -S . -B build/t10 -G Ninja -DCMAKE_BUILD_TYPE=Release
```

Configure from a fresh build directory after switching toolchains. Bundles are signed ad hoc
(`codesign --force --deep -s -`) after each build.

## Plugin hosting and formats

`shell/plugin.cpp` hosts the Engine inside the CLAP plugin. Its 64 Control Slots map to Exposed Controls, `PARAM_VALUE` ramps the Exposed Control over 5 ms, and `PARAM_MOD` sets either global modulation or, with a note address, replaces it for matching Voices. All slots keep the same flags: automatable, modulatable, and modulatable per note id, key and channel. The note port supports CLAP, MIDI and MPE dialects and prefers MPE when the host reports the `auv2` wrapper flavor, otherwise CLAP. `clap.plugin-info-as-vst3/0` reports tuning, brightness and pressure.

State is the current Patch JSON. Saving is canonical and deterministic; loading a broken document is refused and leaves the old Patch and sound unchanged. Saving clears each dirty Control Slot with one atomic exchange before reading its value, so a write during a save is not lost. Reported latency is the Engine's latency for the Patch Settings; activation calls the host's `latency.changed` on the main thread when it differs from the last reported latency, and a change of block size or rate class while active calls `request_restart()`. `reset` resets Voices, Module state and delay tails. `clap.voice-info` reports Polyphony with overlapping notes and announces changes. Raw MIDI uses a 2-semitone bend on every channel unless MPE is on, where the MPE lower-zone defaults apply: 2 semitones on Manager channel 1, 48 on Member channels 2 to 16, exact `(raw - 8192) / 8192` bend scaling, RPN 0 bend ranges and RPN 6 Member channel count. CC 1 is Mod Wheel, CC 11 is Expression, CC 121 resets Pitch Bend, Mod Wheel and Expression to rest, and MPE manager channel 1 reaches every Member of its zone. On-screen moves use `pmo::LiveControllers`, shared with MIDI as one path; the on-screen bend returns to 0 on release and positions are playing state, not saved in a Patch.

Polyphonic modulation is lost under VST3 and AUv2/AUv3: clap-wrapper does not forward `PARAM_MOD` in those formats. The native CLAP format keeps it. See `docs/tools.md` for the note script `slot` and `mod` lines and the `pmo-testhost` bit-identical check.

## Patch Bay and Control Bay (ticket #14)

`shell/ui/` holds the two views over one Patch document: `PatchEditor` (all edits and rules, no GUI),
`Patchbay` and `ControlBay`. They are tested through the offscreen harness in `shell/gui_harness/`,
by named widget rectangles (the names are listed in the headers).

A `PatchbayCanvas`, and a `Patchbay` that owns one, must be destroyed before the `Ui` whose scene
draws it: the node editor lives in that `Ui`'s ImGui context. Declare it after the `Ui`.

## Plugin window (ticket #50 Part 1)

`shell/gui/` uses vendored pugl (`third_party/pugl/`, ISC) and the Dear ImGui OpenGL3 backend,
implements the CLAP `gui` and `timer-support` extensions, and draws the Patch Bay, Control Bay,
Mode Table editor and Wavetable picker over live edits to the running Engine. The file bar opens and
saves Patch JSON (showing `load_patch` errors), and the window redraws only when something changes.
Contracts and reasons are in `docs/window.md`; the Part 2 Mode Table editor contracts are in
`docs/modetable_editor.md`. `tests/test_plugin_window.cpp` (ctest `plugin_window`) drives the real
window from a test host and writes its artifacts under `build/oc/tests/evidence/50/`, copied
explicitly to `evidence/50/`; `tests/modetable/test_modetable_editor.cpp` (ctest `modetable_editor`)
drives the editor through the offscreen harness and writes under `build/oc/tests/evidence/42/`. `tests/wavetable/test_wavetable_picker.cpp` (ctest `wavetable_picker`) drives the Part 3
Wavetable picker and import field; `tests/wavetable/test_wavetable_assets.cpp` (ctest `wavetable_assets`)
checks every factory Wavetable and the stable name list; both write under `build/oc/tests/evidence/43/`
and contracts are in `docs/modules/wavetable.md` and `docs/window.md`.
