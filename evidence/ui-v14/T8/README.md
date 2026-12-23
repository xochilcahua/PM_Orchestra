# T8 evidence: Patch Settings and app Settings

Implementation: `shell/ui/settings/patch_settings.{h,cpp}`, `app_settings.{h,cpp}`, `accent_picker.{h,cpp}`. Both panels draw into the rectangle passed by the host; T3's Inspector hosts them later. They use only T1–T2b `tad/` widgets (`draw_stepper`, `draw_switcher`, `draw_checkbox`, `draw_dropdown`, `draw_tick_slider`, `draw_button`, `draw_color_picker`, `draw_folder_dialog`, `draw_tooltip`, tokens, fonts, icons) and `pmo::PatchSettings` fields directly.

## Behaviour

- Patch Settings binds `polyphony` (1–128), `mono` (switcher POLY/MONO; row label `MONO`), `legato` (checkbox disabled unless Mono), `note_priority` (LAST/LOW/HIGH disabled unless Mono), `glide_time` (seconds, 0–30, 0.005 step, Fine taper; 10 s real fixture displayed), `rate_class` (ECO/NORMAL/HIGH), `block_size` (1–64 dropdown), `seed` (64-bit), `safety_limiter`. `restart_warning` turns on only for Polyphony, Sample Rate or Block Size changes. `on_before_change`/`on_change`/`on_commit` fire for host undo/autosave; edits round-trip through canonical `save_patch`/`load_patch`.
- App Settings takes the host-determined `HostMode`. Audio & MIDI rows, choices, select actions and errors come from `AudioMidiHost`; the panel draws only rows supplied (devices, channels, rates, buffer sizes, MIDI inputs; no MIDI Out). Without a host, and in Plugin mode, the whole Audio & MIDI group is hidden; Plugin shows the host note. MPE is read-only `AUTO` everywhere; the runtime switch is gone. Light is the default; mode, per-theme accents (12 drafting swatches plus typed hex) and UI Scale 75–200 apply to `Theme`.
- Per-user persistence lives outside Patches: `user_settings_path()` is `$HOME/Library/Application Support/PM Orchestra/settings.json` (macOS), `%APPDATA%/PM Orchestra/settings.json` (Windows), `$XDG_CONFIG_HOME/pmo-orchestra/settings.json` or `~/.config/pmo-orchestra/settings.json` (Linux). Only theme mode, per-theme accents, UI scale and storage path are saved; audio/MIDI rows are never saved. Save creates directories and replaces atomically through a temporary file. Missing files yield defaults (`loaded=false`, `damaged=false`); truncated, malformed, wrong-typed or out-of-range files return defaults with `damaged=true` and an error.
- Standalone: `shell/standalone_audio_midi_host.{h,cpp}` implements `AudioMidiHost` over clap-wrapper's existing `clap-wrapper.standalone-features.draft/6` host extension (`shell/CMakeLists.txt`). `Shell` constructs it from the host extension; no vendored code is patched. It can list audio APIs, input/output endpoints, channel names, sample rates, buffer sizes and MIDI inputs, read audio status/last error, and set choices through `request_audio_config` and `request_midi_bindings`.
- `app_version_string()` is `v0.0.1 (27 MODULES)`.
- TAD `draw_stepper` takes `int*`, while the real Patch `seed` is `uint64_t`; the Seed row therefore has a settings-local 64-bit stepper with the same tokens and named parts (`seed/minus`, `seed/val`, `seed/plus`, `seed/input`). There is no standalone TAD text field, so the storage path is changed through the TAD folder dialog rather than a new inline text widget.

## Reviewed goldens

Light goldens at 800x500 and 1344x756, 1x and 2x, plus one dark 800x500 1x sample, in `tests/ui/T8/golden/` and copied here:

- `settings_light_800x500_*`: Patch Settings on the real default fixture `tests/ui/fixtures/three.json` plus Plugin app Settings.
- `settings_light_1344x756_*`: Patch Settings on the real `tests/patch/fixtures/good/07_settings_low.json` fixture (mono, legato, LOW, 0.35 s glide, ECO, block 1, limiter off, warning active), standalone Audio & MIDI rows from `FakeAudioMidiHost`, its no-device error state, and Plugin app Settings with the accent picker open.
- `settings_dark_800x500_1x`: Patch Settings on the real `tests/patch/fixtures/good/08_settings_high.json` fixture (128 Voices, 10 s glide, HIGH, block 64, seed 4294967295, warning active) plus dark Plugin app Settings.

All five images were inspected at 1x and 2x: rows stay inside the 256 px content width (12 px Inspector padding inside 280 px), labels/values/wrapped notes are unclipped, panels stay inside 800x500 and 1344x756, and colours come from light/dark tokens.

## Gate evidence

- `red.txt`: initial test-first build failed on missing `settings/*.h`; `red-audio-midi.txt`: revision test-first build failed on missing `AudioMidiHost`/row types.
- `ctest.txt`: full Release `ctest -j 3`, 159/159 passed.
- `asan.txt`: `test_ui_T8` built with `-O1 -g -fsanitize=address,undefined` and passed (14 cases, 2874 assertions).
- `clap-validator.txt`: `clap-validator 0.4.1` on `PM Orchestra.clap`: 36 passed, 0 failed, 8 skipped (CLAP was not modified; run because `shell/ui/` changed).
- `pc-check.txt`: `scripts/agents/pc-check t/ui-t8` on `20ac9f3`: success, build 19 s, test 489 s, all tests passed.
- `api.md`: T8 API and named-widget contracts.
