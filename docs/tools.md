# Tools and shell contracts

Facts that were only in comments in `shell/` and `tools/`, where losing them would lose a needed fact. `tools/analyze/README.md` already documents the analysis readings.

## pmo-render (`tools/render/`)

`pmo-render patch.json [notes.txt]` renders the Patch JSON and optional note script (format in `tools/render/NOTES.md`) to a 32-bit float stereo WAV at the given `--rate` (default 48 kHz), `--seconds`, `--seed`, `--tempo` and `--rate-class`. `--bench` prints `bench: <seconds> s CPU per second of audio`. `--host-buffer <N|random>` sets the host buffer pattern; output is bit-identical for every pattern. `--clap-beats` rounds the song position to 1/2^31 beat as CLAP does, so that a synced LFO that follows the song can be compared bit for bit with a plugin host. `--dump-schedule` prints the Compiled Schedule including `per-voice:` and `once-per-patch:` Module id lines without rendering. The note script also accepts raw `midi` and `mpe` message lines (see `tools/render/NOTES.md`). Test builds linked with test-only Modules use `pmo-render-test`; the release renderer links the registered production Modules. When the Voice Guard silences a Voice, stderr gets `voice guard: <count> event(s)`.

`pmo-testhost` in `tools/testhost/` loads the built CLAP bundle, loads the same Patch JSON as state, plays the same note script and writes the same WAV using the same host buffer options. Its output is bit-identical to `pmo-render`; `ctest -R testhost` checks five Patches at host buffers 64, 512 and random and writes hashes under `evidence/48/`. `--state-out <path>` saves the loaded plugin state, loads that state back into the plugin, requires the second save to match, and writes it to the path; `test_gallery` uses it to prove every gallery Patch reloads to byte-identical Patch JSON. `scripts/reaper_render_48.lua` sets REAPER's `RENDER_FORMAT` to 32-bit float WAV, so non-finite samples stay visible in the REAPER evidence.

## pmo-moduleref (`tools/moduleref/`)

`pmo-moduleref [output]` writes the deterministic Markdown Module reference from the registered `ModuleInfo`, including the Engine's `audio_in` and `audio_out`, to `output` (default `docs/modules.md`). `ctest -R moduleref` regenerates the file into the build directory and compares it with the tracked `docs/modules.md`; `moduleref_format` checks Choices, copied Inlets and pipe escaping.

## Module icon generator (`scripts/generate_module_icons.py`)

`scripts/generate_module_icons.py [--check]` rasterizes every SVG in `design/icons/modules/` into `shell/ui/tad/module_icon_pixels.h` as the second row of the icon atlas (16 px and 32 px, 8×8 samples per pixel); `--check` writes nothing and exits 1 if the file differs.

## Third-party audit (`scripts/third-party-audit`)

`scripts/package-release [--build build/oc] [--out build/package]` (Linux) packs the built CLAP, VST3 and standalone with `LICENSE`, `THIRD_PARTY.md` and every licence text tracked in the tree into `pm-orchestra-<version>-linux-<arch>.tar.gz`. `scripts/third-party-audit [--root <dir>]` is pure Python 3. It reads `scripts/licence-notices.json`, which records each ported first-party source file with its sources and required notices, the expected licence for every upstream source (including sources without a local licence file such as eurorack, vital and CLAP), the root `LICENSE` SHA-256 and the SHA-256 of every vendored and local licence text. It checks `THIRD_PARTY.md` rows and expected licences, every `third_party/*` folder and `VENDORED.txt` field and licence text, canonical licence files, expected notices, source-commit mentions and ported, adapted or based-on markers in `.h`, `.hpp`, `.cpp`, `.cc`, `.c`, `.inl`, `.mm`, `.py`, `.js` and `.json` files, paths and CMake `FetchContent` and clap-wrapper pins. A missing row, missing file, unlisted ported file, missing or damaged notice, wrong licence or commit, missing or changed licence text or missing or changed `LICENSE` fails the audit. It prints `problem: <reason>` one line per problem and exits 1 when any exist; otherwise it prints a summary and exits 0. `ctest -R third_party_audit` runs the audit and `tests/third_party_audit_test.py`, which plants one fault per rule on a temporary copy of the tree.

## MPE performance test

The scripted MPE performance test is `voices_mpe` with data under `tests/data/mpe/`: three overlapping MPE notes on channels 2, 3 and 4 exercise their own bend and Pressure curves on VCA level, an addressed `PARAM_MOD`, the linear sum and host buffers 1, 17, 512 and random. The test writes its WAV, spectrogram PNG, f0 CSVs, 15-line summary and pressure-step measurement under `build/oc/tests/voices/evidence/53/mpe/`. Regenerate the tracked `evidence/53/mpe/` files once with `build/oc/tests/voices/test_voices_mpe --write-evidence`.

## pmo-mcp (`tools/mcp/`)

`pmo-mcp` is a headless MCP server on stdin and stdout only: newline-delimited JSON-RPC 2.0, no network listener and no socket. It answers `initialize`, `ping`, `tools/list` and `tools/call`; `notifications/initialized` and other notifications get no reply. Malformed JSON returns `-32700` with `id: null`; invalid requests return `-32600`; unknown methods `-32601`; bad tool arguments and unknown tools `-32602`; an internal failure `-32603`. A response keeps the request `id` when it had one. Lines over 16 MiB are rejected without unbounded buffering.

Every `tools/call` success has one `content` item of type `text`. JSON tools put one JSON object in that text; `isError: true` marks an operational failure, whose text is `{"ok":false,"error":"..."}`. `list_modules {}` returns `{"modules":[{"type","label","inlets":[{"id","label","copies"}],"outlets":[{"id","label"}],"parameters":[{"id","label","unit","min","max","default","curve","knob_middle","options"}]}]}` for every registered Module, including the Engine's `audio_in` and `audio_out`; units are `Plain`, `Semitones`, `Decibels`, `Seconds`, `Hertz` and `Choice`, `curve` describes the knob in words, `knob_middle` is the value at its middle, and `options` is empty except for a Choice.

- `validate_patch {"patch": ...}` or `{"path": ...}` validates at 48 kHz and returns `{"ok":true}` or `{"ok":false,"error":"..."}`. `patch` is JSON text when its first non-space character is `{` or `[`, otherwise a file path; `path` is a file path. The error text is `pmo::load_patch`'s.
- `render_patch {"patch": ..., "out": ..., "notes"?: ..., "notes_path"?: ..., "seconds"?: ..., "rate"?: ..., "seed"?: ..., "tempo"?: ..., "rate_class"?: ..., "overwrite"?: ...}` writes a 32-bit float stereo WAV with `pmo-render`'s default 512-frame host buffer and returns `{"path":"...","sha256":"..."}`. `patch` is JSON text or a file path. Defaults are the Patch's seed, 10 seconds, 48 kHz and 120 BPM; the output and hash match `pmo-render` with the same arguments.
- `analyze_wav {"path": ..., "spectrogram"?: ..., "overwrite"?: ...}` returns the exact JSON text of `pmo-analyze --json` with default options, and writes the same spectrogram PNG as `pmo-analyze --spectrogram` when `spectrogram` is given.
- `save_patch {"path": ..., "patch": ..., "overwrite"?: ...}` validates `patch` (JSON text, file path or JSON object), writes `pmo::save_patch`'s canonical text to `path`, and returns `{"ok":true,"path":"..."}`.
- `load_patch {"path": ...}` returns `{"ok":true,"patch":{...}}` with the canonical Patch object, or `{"ok":false,"error":"..."}` with `pmo::load_patch`'s error text.

Writes are confined to a root that defaults to the server's working directory, can be set with `--root <dir>` or `PMO_MCP_ROOT`, and uses `--root` when both are given. Relative write paths resolve against the root. After `weakly_canonical` and symlink resolution, a write target outside the root is rejected; so are a Patch target without `.json`, a render target without `.wav`, a spectrogram target without `.png`, and an existing target unless the call passes `"overwrite": true`. These rejections are JSON-RPC `-32602` errors. Reads (`load_patch`, `analyze_wav`'s `path`, and `render_patch`'s Patch, notes and input paths) may read any file the user can and report failures as tool errors without crashing the server. `render_patch` requires finite arguments: `seconds` above 0 and at most 600, `rate` from 1000 to 1000000, `tempo` above 0 and at most 1000, and a non-negative integer `seed`; out-of-range values return `-32602` with a message naming the limit.

Claude Code project config (`.mcp.json`):

```json
{
  "mcpServers": {
    "pm-orchestra": {
      "command": "/absolute/path/to/pmo-mcp",
      "args": []
    }
  }
}
```

OpenCode config (`opencode.json`):

```json
{
  "$schema": "https://opencode.ai/config.json",
  "mcp": {
    "pm-orchestra": {
      "type": "local",
      "command": ["/absolute/path/to/pmo-mcp"],
      "enabled": true
    }
  }
}
```

## Live standalone MCP (`--mcp`)

Started with `--mcp`, the standalone app serves the same newline JSON-RPC 2.0 on stdin and stdout while its window and audio run, with no network listener and no socket. Only a host whose `clap-wrapper.host-information/0` flavor is `standalone` and whose process arguments contain `--mcp` starts the server; plugin formats (`clap`, `vst3`, `auv2`, `auv3`, `aax`) never do, and a standalone without `--mcp` is unchanged. The MCP client launches the process, so it owns stdin/stdout; diagnostics stay on stderr. Writes use the Part 1 root (working directory, or `PMO_MCP_ROOT`) and the same read/write rules.

In live mode `tools/list` keeps the six Part 1 tools and adds five; every tool executes its edit on the host's main thread through `PatchEditor`, never touching audio-thread state directly. Parameter changes use the same lock-free live queue and 5 ms ramp as Control Bay, and `get_patch` syncs host Control Slot changes into the canonical Patch. The window sees MCP edits because both go through the same editor, and `get_patch` sees window edits.

- `load_patch_live {"patch": ...}` or `{"path": ...}` validates and replaces the running Patch through `load_patch_state`. A broken Patch returns normal content `{"ok":false,"error":"<load_patch error>"}` and leaves the old Patch and Engine playing. A settings change (block size, rate class or Polyphony) follows state loading and requests a host restart; same-settings changes compile on the main thread and swap through the Engine queue.
- `get_patch {}` returns `{"ok":true,"patch":<canonical Patch object>}` for the Patch that is playing, including pending Control Slot values.
- `set_parameter {"module": <Module id>, "param": "<Parameter id>", "value": <finite number>}` range-checks the Parameter and calls `PatchEditor::set_param` (clamping is not needed; Choice values round as in the editor). Unknown Module or Parameter, non-finite values and values outside the Parameter's range are JSON-RPC `-32602` errors. It returns `{"ok":true,"value":<effective value>}`.
- `play_notes {"notes": ...}` or `{"notes_path": ...}` parses the `pmo-render` note script format and schedules it against the audio clock. Parse errors, including unsupported `midi`/`mpe` lines, are `-32602`; an inactive Engine or a full queue is an `isError` tool error. It returns `{"ok":true,"start_frame":N}`; `start_frame` is aligned to the host buffer (and a 64-frame quantum boundary), at least two host buffers ahead, and after all previously scheduled events so the single-producer ring stays ordered. Events are applied on the audio thread at their exact sample offsets interleaved with host CLAP events.
- `read_meters {}` returns `{"ok":true,"peak":[left,right],"rms":[left,right],"voice_guard_events":N}`. Peak and RMS are over the output written since the previous call and reset on each call (zero when no frames were rendered); `voice_guard_events` is the Voice Guard event count accumulated since the previous call, including across live schedule swaps.

The live audio path allocates neither on the audio thread nor in the Engine; meters and the audio clock are lock-free atomics updated beside `plugin->process`. `tests/mcp/test_live_host.cpp` is the headless test host: it reports standalone (or another) flavor, runs a fixed-clock 512-frame 48 kHz fake audio device with `pmo-render` tempo/transport, captures a continuous float32 WAV, and exposes `org.pmorchestra.live-probe/1` for window-style `PatchEditor` edits and reads. `ctest -R mcp_live` drives it with `tests/mcp/test_live_mcp.cpp` and checks the live tools, both-way edit visibility, silence then signal meters, broken-Patch refusal, bit-identical output against `pmo-render` after slicing at `start_frame`, clean gating without `--mcp` and outside `standalone`, malformed/oversized lines, and zero audio-thread allocations.

Claude Code project config for the live standalone (`.mcp.json`):

```json
{
  "mcpServers": {
    "pm-orchestra-live": {
      "command": "/absolute/path/to/PM Orchestra",
      "args": ["--mcp"]
    }
  }
}
```

OpenCode config (`opencode.json`):

```json
{
  "$schema": "https://opencode.ai/config.json",
  "mcp": {
    "pm-orchestra-live": {
      "type": "local",
      "command": ["/absolute/path/to/PM Orchestra", "--mcp"],
      "enabled": true
    }
  }
}
```

## CLAP shell (`shell/plugin*.cpp`)

The shell hosts the Engine. State, presets and plugin state are the Patch JSON returned by `save_patch`: saving returns the current Patch, loading into a new instance and saving again is byte-identical, and a broken document is refused with the old Patch (and its engine) kept. Slot values the host changes are saved into Exposed Control Parameters and into the Patch's unknown `clap_slots` object, so even unmapped slots survive a state round trip. Control Slot `PARAM_VALUE` reaches its Exposed Control with the Engine's 5 ms ramp; `PARAM_MOD` without an address sets global modulation, while a note address replaces it for every matching Voice using the wildcard tuple `(port, channel, key, note_id)` and only affects per-Voice Modules. A once-per-Patch Module uses global modulation only.

All 64 Control Slots have the same flags: automatable, modulatable, per note id, per key and per channel. The note port supports CLAP, MIDI and MPE dialects; its preferred dialect is MPE when `clap-wrapper.host-information/0` reports `auv2` or `auv3`, otherwise CLAP. `clap.plugin-info-as-vst3/0` reports tuning, brightness and pressure expressions. `clap.voice-info` reports `count = capacity = Polyphony` with overlapping notes, and announces changes when Polyphony changes. Reported latency is the Engine's one-quantum plus converter latency for the Patch Settings. During activation the shell remembers the last reported latency and calls the host's `latency.changed` on the main thread when it differs; a change of block size, rate class or Polyphony while active calls `request_restart()`. Live state edits with unchanged settings compile on the main thread and swap through the Engine's lock-free queue at a quantum boundary; unchanged Modules keep state, voice-mode settings keep held notes sounding, per-note `PARAM_MOD` survives for sounding Voices, and Audio Out applies the swap click correction only when the output path changed. A state save clears each Slot dirty flag before reading its value with one atomic exchange so an audio-thread write during the save is not lost. `reset` resets the Engine's Voices, Module state and delay tails. While inactive the main thread frees returned schedules itself.

`NOTE_END` is emitted exactly once for every host note when its Voice ends, is stolen, is choked, or is merged into a mono/legato Voice, carrying the real sample time in the process call. Control Bay automation, MIDI CC 1 and CC 11, Reset All Controllers (CC 121), pitch bend and note expressions map to the Engine's Note In. Raw MIDI uses a 2-semitone bend range on every channel unless MPE is on (the `auv2`/`auv3` wrapper flavor that prefers the MPE dialect); with MPE on channel 1 is the manager with 2 semitones and channels 2 to 16 are members with 48 semitones. Pitch bend is `(raw - 8192) / 8192` of the channel's range, so a Member bend of +8191 adds `48 * 8191 / 8192` semitones and the Manager bend adds `2 * 8191 / 8192`, both adding on Members. Note In's `bend_to_pitch` Choice, On by default, decides whether pitch bend moves Pitch; Off ignores MIDI and per-note MPE bends for Pitch while the Pitch Bend Outlet still carries the normalized bend, and CLAP Tuning expressions stay. CC 1 drives Mod Wheel, CC 11 drives Expression (resting at 1), and CC 121 returns all three to rest; values follow the note's channel and in MPE the manager channel reaches every member channel of its zone. RPN selection is per channel and starts unselected; RPN 127/127 and any NRPN selection select nothing. Data entry is kept per RPN: CC 6 sets the MSB and clears the LSB, CC 38 sets the LSB and keeps the MSB. RPN 0 sets bend sensitivity in semitones and hundredths; on any Member it applies to every Member of the zone. RPN 6 is accepted only on the Manager and resets all ranges to 2 for the Manager and 48 for Members, even after custom ranges. Channels outside the zone use the ordinary 2-semitone range and receive no Manager bend. The last bend, pressure and CC 74 of each channel are kept with no note playing and applied on the first sample of the next note; `reset` clears all of this MIDI state. On-screen Pitch Bend, Mod Wheel and Expression enter the same path through `LiveControllers`: each reaches all 16 channels: the manager carries it to the Members of its zone, and every channel outside the zone (all of them with MPE off or after RPN 6 = 0) takes it as its own value. When RPN 6 moves a channel into or out of the zone, an on-screen bend that was the last bend on that channel is neither doubled nor lost; the last MIDI or on-screen move wins, `controller_position` reports the value in use, releasing the on-screen bend returns it to 0, and the positions are playing state, never saved in a Patch. An on-screen move changes the kept channel state at the block start, exactly as a MIDI move does. When the block's buffer has no room, only the sending waits: a per-channel mask marks what is unsent, each value is read from the state when it is sent, and `controller_position` changes at that time. The shared live-event buffer reserves room for pending controllers so a stream of live Parameter edits cannot starve them. The note script's `midi` and `mpe` lines apply the same raw MIDI messages in sample order, and the first `mpe` line resets ranges at its own sample time. `pmo-testhost` sends the raw `midi` and `mpe` lines as CLAP MIDI events and enables the MPE Lower Zone when the script has an `mpe` line.

Polyphonic modulation is lost under VST3 and AUv2/AUv3 because clap-wrapper does not forward `PARAM_MOD` in those formats; the native CLAP build keeps it.

`test_plugin_random_changes [first_seed [count [seconds]]]` (`ctest -R plugin_random_changes`) runs repeatable seeded random edits, saves, loads, reactivations, resets, damaged states and concurrent audio blocks against the CLAP plugin, writing any failing Patch to `build/.../tests/plugin_random_changes/`.

## Plugin window (`shell/gui/`)

The CLAP `gui` extension embeds a pugl OpenGL 3.2 core view with Dear ImGui and imgui-node-editor in the host's window; a 16 ms timer drives it (our own on macOS, `clap.timer-support` elsewhere). Patch Bay, Control Bay, the Part 1 Mode Table editor and Wavetable picker edit the running Engine through `PatchEditor` edits: Parameters travel on a lock-free live event queue, structure and data edits compile with the NodeCache and swap through `Engine::post_schedule`. Contract details, the test-only `org.pmorchestra.window-probe/1` extension and pugl/OpenGL recipes are in `docs/window.md`. `ctest -R plugin_window` runs the test host and writes its PNGs, WAVs and log under `build/oc/tests/evidence/50/`; the tracked `evidence/50/` copies are copied explicitly. `ctest -R modetable_editor` drives the Part 2 Mode Table editor through the offscreen GUI harness and writes screenshots to `build/oc/tests/evidence/42/`; contracts are in `docs/modetable_editor.md`. `ctest -R 'wavetable_assets|wavetable_picker'` runs the Part 3 factory asset checks (ModuleRig renders measured with `pmo-analyze`, `factory-list.txt`) and picker GUI checks; output goes to `build/oc/tests/evidence/43/` and the tracked `evidence/43/` copies are copied explicitly. `pmo-build-wavetables` in `tools/wavetables/` generates the compiled factory table source from `third_party/akwf/` and the Wavetable generator.

## Golden images (`shell/gui_harness/`)

With the environment variable `PMO_UPDATE_GOLDEN=1`, `check_golden` writes the actual image to the golden path and returns ok. Otherwise a missing or unreadable golden, or a size mismatch, gives `ok = false`, and on failure a diff image is written to the diff path. A bad pixel is any pixel with a channel differing by more than the tolerance.
