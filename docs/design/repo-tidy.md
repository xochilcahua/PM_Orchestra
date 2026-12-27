# Tidy-up: names that explain themselves

Asked for by the human on 2026-12-26. Rule: `AGENTS.md`, "Self-evident repo". Found by a check of all tracked files. The renames wait until the version 2 branches are joined, because they touch files that every branch changes.

## 1. UI tests named after tickets

Folders under `tests/ui/` and their CTest names (`ui_<folder>`) get the name of their subject. The pictures move with them. `evidence/` keeps ticket numbers.

| Now | New |
|---|---|
| `T1` | `theme` |
| `T2a` | `value_widgets` |
| `T2b` | `popups_and_tables` |
| `T3` | `chrome_and_files` |
| `T4a` | `canvas` |
| `T4b` | `module_boxes` |
| `T5` | `cables` |
| `T6a` | `commands_and_history` |
| `T6b` | `menus_and_shortcuts` |
| `T7` | `inspector` |
| `T8` | `settings` |
| `T9a` | `control_bay_layout` |
| `T9b` | `control_bay_controls` |
| `T10` | `control_bay_envelope_and_lfo` |
| `T11` | `module_graphics_sources` |
| `T12` | `module_graphics_effects` |
| `T13` | `mode_table_editor` |
| `T14a` | `wavetable_picker` |
| `T14b` | `curve_editor` |
| `T15` | `preset_bay` |
| `T16` | `keyboard_walkthrough` |
| `T17` | `bypass_and_replace` |
| `T18` | `daily_use` |
| `V11canvas` | `canvas_moves_and_routes` |

Also `tests/acceptance/t9_check.sh`, `t12_check.sh` and `tests/module/t9_modules.h`: name them after what they check.

## 2. Tests lying loose in `tests/`

34 test files. Move them beside their kind: `test_analyze_*` to `tests/analyze/`, `test_dsp_kit_*` and `test_lanes*` to `tests/dsp/`, `test_plugin*` and `test_shell_entry` to `tests/plugin/`.

## 3. Files with more than one subject

| File | Lines | Parts |
|---|---:|---|
| `modules/wavetable/wavetable.h` | 3414 | Tables, reading, phase warps, the Module |
| `shell/plugin.cpp` | 2260 | State, Parameters, notes, extensions |
| `core/src/engine/schedule.cpp` | 2175 | Building, running, swapping |
| `shell/ui/patchbay/patchbay.cpp` | 1892 | Input, selection, drawing |

`shell/ui/tad/icons.cpp` is long but holds one thing, the icon data.

## 4. Comments

A search of all first-party code found no explaining comments apart from one line in a script, now removed, and seven source notes longer than the one line that `AGENTS.md` allows. They are shortened with the join.

The search becomes a test, so that a new comment fails the suite.

## Done when

- Full suite as before, with the same number of checks.
- Every moved picture is byte-identical.
- No path in `docs/`, `scripts/` or CI points to an old name.
