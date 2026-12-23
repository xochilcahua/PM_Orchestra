# T4b evidence: Module boxes and Parameter controls

## What is implemented

T4b replaces the T4a placeholder drawing with real Module boxes from the Registry and real Patches, using TAD widgets (`draw_knob`, `draw_vslider`, `draw_tick_slider`, `draw_dropdown`, `draw_switcher`, `draw_stepper`) and TAD tokens/fonts/icons. No prototype source is compiled or copied.

- All 27 built Modules render in EXP/CMP/MIN; `string` and `midi_out` are absent from the Registry and box layout skips unknown types.
- EXP shows one reviewed table of main controls; CMP uses interactive compact controls (one shared label column and one shared readout column per box, so every one-line tick track starts and ends at the same x; labels/readouts sized to the widest label and to the formatted range extremes; compact choice widgets); MIN keeps header, ports and pins with no Parameter controls.
- Header: density cycle button (`density-exp/cmp/min` icons, cycles EXP/CMP/MIN and saves C1 `density`), real Module icon, uppercased title (saved `label` or real `ModuleInfo::label`), editor mark for Wavetable/Modal/EQ/Compressor with click callback, `VOICES>MIX` voice-boundary tag with accent header underline, error icon, bypass tag, selected dot.
- Pins: real inlet/outlet circle pins and Parameter diamond pins, 9 px world-space pins (T4a geometry), connected fill, hover accent, multi-cable counts on Inlet/Parameter labels.
- Parameters: real `ParamInfo` ranges/defaults/options, real labels and units, Choice index↔label mapping, keyed disabled rules for Strike `length` (Mallet), Filter `gain` (only Bell/Low Shelf/High Shelf visible/enabled), Drive `crush` (Bit/Rate Crush), LFO/Delay `rate`/`time`/`division` (Tempo), Modal `b_ratio`/`coupling` (real non-empty `table_b`), Wavetable Fine `-1..1` Semitones displayed as `-100..100` cents with typed/drag mapping, Filter gain row appearing for Bell/Low Shelf/High Shelf. Compact numeric readouts are click-to-edit starting from the shortened shown text (e.g. `1.0K /S`, `1.50 KHZ`); Enter or focus loss commits the parsed value, while unchanged or equal-parsed text commits nothing and leaves `edit_revision()` unchanged.
- Saved `bypass: true` renders the bypassed appearance (disabled border, subtle header, dimmed body, `BYPASS` tag, no selected dot); T17 adds the bypass controls and T17 owns toggling. Session error state (`PatchBay::set_module_error`) renders red header/border, error icon and wrapped error bar; it is not saved.
- Input: clicking density/editor/Parameter controls does not start canvas selection/marquee/header drag; pan/zoom keep working. Double-clicking a Module header or background calls the same `on_open_editor` callback as the editor mark when the Module has an editor; double-clicking a Parameter control still resets that control in TAD and does not open the editor (T13/T14a own editor frames).
- Geometry: `module_box_size` computes the real content height; width keeps the T4a formula (`156` MIN; `clamp(140+24*params,176,268)`). T4a geometry expectations and its small/stress/dark goldens were refreshed because the boxes replace the placeholders; T4a's empty goldens are unchanged.
- LOD: Far hides Parameter controls; Parameter controls are also hidden below 0.75 canvas zoom because TAD widgets clamp theme scale to 75–200%. T4a's Mid/Far box visibility is unchanged. This is the one TAD-based limitation (no widget copy workaround).

## Reviewed EXP/CMP main-control table (single table in `param_controls.cpp`)

Filter `gain` is shown only when `response` is Bell, Low Shelf or High Shelf. Weights, widget kinds and centred flags are in the reviewed `MainParamSpec` rows. One shared format/parse table (`shell/ui/patchbay/param_format.cpp`) derives every Parameter's unit, int/choice classification and display↔engine scale from real `ParamInfo` metadata, and both boxes and Inspector call it; `expose.cpp` only forwards to it. Coarse (Additive, Analog Osc, Wavetable) and Phaser Sweep show semitones as `ST`; Wavetable Fine stays `cents`; LFO `phase_offset` scales as `%`; Delay low/high cut show and accept Hz. The parser accepts k/K/kHz/Hz, ms/s, dB, st, ct, %, x, `:1`, oct, bits or factor, cycle, choice labels and color names, and never treats a different unit as a plain number.

| Module | EXP/CMP main controls (widget, display unit) |
| --- | --- |
| `note_in` | none |
| `voice_mix` | `max_tail` (knob, s / ms) |
| `audio_in` | none |
| `audio_out` | `gain` (knob, dB) |
| `envelope` | `delay` (knob, s / ms), `attack` (knob, s / ms), `decay` (knob, s / ms), `sustain` (knob), `release` (knob, s / ms) |
| `lfo` | `shape` (dropdown, list), `rate` (knob, Hz), `sync` (switcher, list), `division` (dropdown, list) |
| `analog_osc` | `coarse` (knob, semitones), `shape` (knob), `pulse_width` (knob), `unison` (stepper, list) |
| `wavetable` | `frame` (knob), `warp_model` (dropdown, list), `warp_amount` (knob), `coarse` (knob, semitones), `fine` (tick, cents) |
| `operator` | `ratio` (knob, x), `level` (knob), `feedback` (knob), `warp_model` (dropdown, list) |
| `additive` | `model` (switcher, list), `centroid` (knob), `slope` (knob), `bumps` (knob) |
| `noise` | `color` (knob), `density` (knob, per second), `rate` (knob, Hz) |
| `strike` | `model` (switcher, list), `hardness` (knob, Hz), `length` (knob, s / ms), `level` (knob) |
| `particles` | `density` (knob, per second), `decay` (knob, s / ms), `grain` (knob), `level` (knob) |
| `modal` | `pitch` (knob, Hz), `decay` (knob, s / ms), `damping` (knob), `position` (knob) |
| `blown` | `model` (switcher, list), `pitch` (knob, Hz), `breath` (knob), `tension` (knob) |
| `filter` | `response` (dropdown, list), `slope` (switcher, list), `cutoff` (knob, Hz), `resonance` (knob), `gain` (tick, dB, conditional) |
| `analog_filter` | `model` (switcher, list), `cutoff` (knob, Hz), `resonance` (knob), `drive` (knob) |
| `eq` | `low_gain` (knob, dB), `bell1_gain` (knob, dB), `bell2_gain` (knob, dB), `high_gain` (knob, dB) |
| `drive` | `model` (dropdown, list), `drive` (knob, dB), `bias` (knob), `level` (knob) |
| `chorus` | `model` (dropdown, list), `rate` (knob, Hz), `amount` (knob), `mix` (knob) |
| `phaser` | `center` (knob, Hz), `feedback` (knob), `rate` (knob, Hz), `mix` (knob) |
| `freq_shifter` | `shift` (knob, Hz), `feedback` (knob), `mix` (knob) |
| `delay` | `time` (knob, s / ms), `division` (dropdown, list), `feedback` (knob), `mix` (knob) |
| `reverb` | `model` (switcher, list), `size` (knob), `decay` (knob, s / ms), `mix` (knob) |
| `compressor` | `bands` (switcher, list), `attack` (knob, s / ms), `release` (knob, s / ms), `output_gain` (knob, dB), `mix` (knob) |
| `vca` | `gain` (knob) |
| `mixer` | `level1` (v-fader, dB), `level2` (v-fader, dB), `level3` (v-fader, dB), `level4` (v-fader, dB) |

## Reviewed goldens

Copies are in `golden/` and committed under `tests/ui/T4b/golden/`:

- Light: `boxes_small_*`, `boxes_multi_density_*` (including the error state on VCA), `boxes_stress_*` at 800x500 and 1344x756, 1x and 2x (12 images).
- Dark sample: `boxes_small_dark_800x500_1x.png` (accent `#3B6EA5`).

Every image was read back before committing. Small and multi-density boxes, headers, pins, controls, labels and the wrapped error bar fit inside 800x500 and 1344x756 with no clipping or overlap; the 100-Module stress page fits in both viewports and the grid; the dark sample uses the dark tokens.

Fixtures are generated by `tests/ui/T4b/fixtures/make_fixtures.py` from the real Registry Module types (no prototype lists): `small.json`, `multi_density.json`, `stress100.json`, `all27_{exp,cmp,min}.json`, `bypass.json`, `label.json`, `modal_b.json`, `modal_no_b.json`.

## Tests and measurements

`tests/ui/T4b/` contains `test_mapping.cpp` (27 Registry types, hidden Types absent, reviewed main table, all Choice index/label mappings, Wavetable Fine cents mapping, display units, all disabled rules incl. Modal Table B data), `test_boxes.cpp` (16 cases, 36,031 assertions: every Module in EXP/CMP/MIN: header/icon/editor/voice/ports/pins/controls; token pixels; selection brackets/dot; bypass; error; density cycle saved; compact shared label/readout columns and unclipped labels/readouts at defaults and real range extremes for all 27 Modules; editor-mark click plus header/background double-click callback and control double-click reset; knob/fader/switcher/dropdown/stepper/tick interactions; disabled edits; Wavetable Fine typed mapping; idle redraw 0), `test_param_format.cpp` (3 cases: all 27 Modules / 168 real Parameters × 50 values = 8,400 formats roundtrip through both Inspector and box parse within shown precision, typed unit/scale coverage, compact box entry commits change and leaves unchanged/equal text and `edit_revision()` untouched) and `test_golden.cpp` (goldens + 100-Module frame). Together `test_ui_T4b` has 19 cases, 111,728 assertions. `tests/ui/T7/test_param_format_entry.cpp` adds the cross-check that Inspector accepts Delay Low Cut's default text and never commits unchanged text; `test_ui_T7` has 13 cases, 7,446 assertions.

Measured on Apple M4 Pro, macOS, arm64, Release, idle, median of 9 after 6 warm-ups, clean ImGui CPU frame (same method as T4a baseline):

- T4b 100 Modules (`stress100.json`, fit view): 800x500 median **0.1817 ms**; 1344x756 median **0.2222 ms**; budget 4.0 ms. T4a baseline old view was 0.3704 ms (800x500) and 0.3788 ms (1344x756). Raw: `perf_100_modules.txt`.
- Idle redraw: 0 changed draw hashes over 30 idle ticks (`test_boxes.cpp`).
- Release `ctest -j 3` on `65ec210`: **167/167 passed** (288.70 s) (`ctest.txt`).
- ASan+UBSan `-O1` (`build/t4b-asan`, `-fsanitize=address,undefined -fno-omit-frame-pointer`) on `65ec210`: `test_ui_T4b` 19/19 cases, 111,728 assertions, 100-Module medians 0.8303 / 0.9695 ms (40 ms sanitizer budget); `test_ui_T7` 13/13 cases, 7,446 assertions; `test_ui_T2a` 13/13 cases, 4,510 assertions, 200-widget median 1.6053 ms; no sanitizer reports (`asan.txt`).
- `clap-validator` 0.4.1 on `build/t4b-release/pm_orchestra_assets/PM Orchestra.clap`: 44 tests run, 36 passed, 0 failed, 0 warnings, 8 skipped (`clap-validator.txt`), last run on `ee71def` and not rerun on the UI-only changes in `65ec210`.
- `scripts/agents/pc-check t/ui-t4b` on commit `65ec210`: **success**, 166/166 Linux tests passed, build 35 s, test 534 s; Linux 100-Module T4b medians 0.3161 ms (800x500) and 0.3915 ms (1344x756) vs 4 ms budget (`pc-check.txt`).

## Not verified in T4b

- Module graphics (T11/T12), Cables (T5), menus/shortcuts (T6b), Inspector (T7), Control Bay envelope/LFO (T10), editor frames (T13/T14a/T14b), bypass toggles (T17) and visualizer placeholders are not in T4b.
- Parameter controls are hidden below 0.75 canvas zoom because TAD widget themes clamp scale to 75–200%; Mid (0.48–0.65) still shows boxes/ports and hides controls. No TAD widget was copied to work around this.
- TAD widgets do not provide a built-in tooltip argument; tooltip hooks on density/editor marks are not wired in T4b (the density tooltip text is not shown).
