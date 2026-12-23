# T6a evidence: Patch Bay commands and undo

## What is implemented

- `shell/ui/patchbay/history.{h,cpp}`: `PatchHistory` with `record`, `group`, `undo`, `redo` (plus `can_undo`, `can_redo`, `undo_depth`, `redo_depth`, `limit`, `last_label`, `clear`). Full `Patch` plus canonical `save_patch()` snapshots; default 60 steps. `record` marks the state before a top-level edit/drag; `group` records one step only when bytes change and folds nested groups.
- Restores use the smallest safe `PatchEditor` path: Parameter/Choice through `set_param` (only `Edit::Parameter`, structure revision unchanged, no restart); position/density through `move_module`/`set_density` (`PatchOnly`); Mode Table data through `set_data` (`Data`); all remaining fields through `replace_patch_silently` plus exactly one matching `on_edit` (`Exposed`, `Structure` or `PatchOnly`). Unknown/legacy fields round-trip byte-for-byte. The Shell's `Edit::Exposed` path updates Control Slots and compiles/posts the schedule, verified in the real plugin test.
- `shell/ui/patchbay/commands.{h,cpp}`: `PatchCommands` add, duplicate, Alt-drag clone, copy/paste, delete, auto-arrange all/selected, grab, starter load, undo/redo. Real Registry Module types/labels/defaults and real Patches only; `string` and `midi_out` are absent and rejected. Paste keeps internal Cables with remapped new Module ids; repeated paste cascades; external Cables stay out. Auto-arrange follows the prototype tier rule over real `module_box_size` with fixed spacing 50. Grab is one `GRAB MOVE` undo step; Escape cancels without an entry.
- `docs/design/ui-v14-patchbay-commands.md` (copy in `api.md`) is the contract. No existing view or `plugin_gui.cpp` was changed; the old Patch Bay remains the default. No first-party comments were added beyond SPDX/shebangs.

## Reviewed goldens

In `tests/ui/T6a/golden/` and `golden/`: `commands_arranged_light_{800x500,1344x756}_{1x,2x}.png`, `commands_pasted_light_{800x500,1344x756}_{1x,2x}.png`, `commands_arranged_dark_800x500_1x.png`. Light arranged page shows the four-Module real Patch after `auto_arrange_all` with tier split, T5 Cables and `ARRANGED ALL (SHIFT+A)` toast; pasted page shows the VCA + Voice Mix clone group selected (accent brackets and Cable highlight) with remapped Cables and `PASTED 2 MODULE(S)` toast. All boxes, headers, pins, labels, Cables, brackets, top bar, toast fit with nothing clipped/overlapping/cut off at both sizes and 2x. Fixtures from `tests/ui/T6a/make_fixtures.py` read real Module dirs.

## Tests and measurements

`tests/ui/T6a/` has 19 cases / 2,417 assertions: 60-step boundary; redo clearing; every editable field round trip; Parameter-only restore sends only `Edit::Parameter` with unchanged structure revision; non-Parameter restore emits exactly one matching kind; legacy snapshot byte round trip; three 60-step deterministic random edit sequences (undo all byte-identical start, redo all byte-identical final); all command interactions; whole-Patch caller notification counts; goldens; idle redraw 0 over 30 ticks; 100-Module arrange/frame benchmark. `tests/test_plugin_edits.cpp` adds the real CLAP plugin Exposed-deletion undo test.

Release Apple M4 Pro arm64: T6a 100-Module arrange median 0.260 ms and clean frame 0.046/0.071 ms at 800x500/1344x756 (budget 4 ms; `perf_100_modules.txt`). Joined b/ui-5 gate logs are in `joined.md`, `ctest.txt`, `asan.txt`, `clap-validator.txt`, `pc-check.txt`; initial red tests are in `red.txt`; joined pre-fix failures in `red-joined.txt`.

## Not verified

T6b switch-over/menus/shortcuts; Inspector/Cables/Control Bay call sites were not edited to call `PatchHistory` (interface and call-pattern tests only); native plugin-window/trackpad goldens. T5 junction review found the prototype excludes feedback Cables from junctions, so no T5 dot was added.

## Blind-audit fixes (2026-12-23)

Commits: `9527728` test probe for running Engine Parameter values; `321b415` failing tests for all five faults; `1c9a766` state sync; `202934d` V14 editor history wiring and drag undo guard. The contract in `docs/design/ui-v14-patchbay-commands.md` (copy `api.md`) now states undo/load semantics for host-automated values, the live-value reset and smooth ramp, ordinary edits keeping live values, and ignoring undo/redo during drags.

Fixes:

- Loads (Open, Starter, host state) and undo/redo resynchronise host Control Slots and Engine to the restored Patch; bound slots take Exposed Control Parameters and `clap_slots` only fills unmapped slots. Restore sets `Edit::restored`; Parameter-only undo still edits live Parameters and exposed slots without compiling; PatchOnly restores update exposed live values without compiling; Structure/Exposed/Data/Loaded restores compile and post with live reset. Engine reset copies live state then ramps to Patch values over the existing Parameter ramp, preserves per-note and global `PARAM_MOD` and graph crossfades.
- `V14PatchBay` attaches its `PatchHistory` to `ModeTableEditor` and `WavetablePicker`; Mode Table and Wavetable edits now undo/redo through the real window.
- `Ctrl+Z`/`Ctrl+Y` are ignored during any active drag, including Patch Bay move/Cable/knob, Grab-armed move, Inspector Parameter/Cable Amount/Patch Settings, Control Bay knob/deck/envelope/LFO and performance deck bars; each drag remains one undo step.
- `tests/test_plugin_edits.cpp`: 11 cases / 17,340 assertions, including structural/automation undo, Cable-delete undo, knob then state load/Open/Open undo, ordinary structure keeping live automation, and a fixed-seed property test (2 seeds x 40 steps of edits, automation, bypass, undo, redo, Open and state load checking Engine, Patch, saved state and all 64 Slots every step). `tests/ui/T17/test_t6a_audit.cpp`: 4 cases / 107 assertions for Mode Table/Wavetable history and all drag kinds; full T17 is 16 cases / 460 assertions.
- Pre-fix red evidence: `audit-red.txt` (`test_plugin_edits` 4 failed cases, `test_ui_T17` 4 failed cases).

Gate on `202934d`:

- `ctest.txt`: full Release ctest `-j 3`, 177/177 passed, 312.86 s.
- `asan.txt`: ASan+UBSan `test_plugin_edits` 11/11 (17,340), `test_ui_T17` 16/16 (460), `test_ui_T6a` 19/19 (2,417), `test_ui_T6b` 18/18 (593), `test_plugin` 53/53 (1,686,387), no sanitizer reports.
- `clap-validator.txt`: 44 run, 36 passed, 0 failed, 0 warnings, 8 skipped.
- `pc-check.txt`: Linux `pc-check t/ui-t6a` success `202934d`, build 213 s, test 535 s, 176/176 (macOS-only window test excluded), `t6a_arrange_100` 0.4653 ms, `t6a_frame_100` 0.0742 ms (budget 4 ms).
