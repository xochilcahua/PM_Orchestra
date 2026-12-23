# T16 evidence: Integration, performance and evidence gate

This directory records the original T16 gate (`d22c3c5`) and the follow-up repair gate. Follow-up failing tests were committed first at `5854623` (`followup-red.txt`: 13 cases, 4 passed, 9 failed, 537 failed assertions). The implementation under test is `970c7f7`, `f3d6df3`, then `a159326` (red automation test) and `26ecbfe`; `red.txt` retains the earlier T16 red run.

## Follow-up repairs

- **Responsive top bar.** At every integer scale 75–200%, every tested window from 800x500 through 1920x1080, both bays, Inspector open/closed, long Patch name/file path and an Error toast, every named top-bar rect is positive, stays in the top bar and viewport, and no rect pair overlaps. Wide layouts keep one row; narrow layouts shorten the name, keep a positive field minimum, then wrap Open/Save/bay switcher to a second row. Workspace and Control Bay deck geometry sit below the measured top bar.
- **Inspector access.** At 200% in 800x500 the Inspector is 560px wide, its handle stays clickable, collapsing gives a 24px strip, reopening restores 560px, and every Settings and Patch control scrolls into `inspector/scroll` and is reachable.
- **Real v14 fixture.** `tests/window/fixtures/window_v14.json` replaces the unregistered `t_string` Module with real `vca`; all six Modules resolve in `Registry`, carry `IconAtlas` Module icons and have non-overlapping `layout_canvas_boxes` rects. `expected_edit_patch_v14.json` keeps the ON expected Patch while restoring the OFF `expected_edit_patch.json`.
- **Keyboard-only walkthrough.** `test_keyboard_walkthrough` drives `V14PatchBay` with keys alone: Tab search adds VCA, Control Bay Tab/RightArrow raises gain, N closes/reopens Inspector, 1/2 switch bays and Ctrl+S writes the saved JSON.
- **Widget key ownership.** Knobs, sliders, Inspector parameters, Control Bay knobs/deck master, envelope cells, open dropdowns, context menus, accent/color pickers and dialogs claim the keys they consume; shortcuts require `GetKeyOwner == NoOwner` and extra open menus suppress shortcuts. Backspace/Delete reset the hovered widget without deleting selected Modules; Home resets/adjusts the widget without moving the view.
- **Cable click versus drag.** Clicking a cabled inlet pin keeps the Cable (Amount 0.25 stays 0.25) with zero undo/redo steps and unchanged saved state. Moving more than the drag threshold detaches only then; re-patching carries the Amount over and records one undo step.
- **Pitch Bend release.** Bay switch, Inspector toggle, dialogs/editor windows, undo, Open, focus loss, explicit cancel, ControlBayView destruction and plugin shutdown release Pitch Bend to 0.0. The transition tracker also covers modal/context-menu/alert/editor transitions.
- **Click-through blocking.** While an editor window, menu or dialog is open, Patch Bay module boxes/canvas and Control Bay controls, scroll content and Performance Deck bars ignore clicks; frame snapshots prevent click-through during the closing frame. Tested with Mode Table open over Patch Bay and Control Bay deck/control.
- **Red-test corrections (test bugs corrected without dropping failures).** Follow-up scroll checks use ±1 wheel steps because ±2 overshot the valid scroll window at 200%; the knob rect is re-read after the test changes canvas zoom; `modal_table.json` exposes `pitch/2` so Control Bay has a real control to protect; and expected toast/top-bar height checks match `ADDED VCA 2` and the allowed wrapped height. Every actual product fault stayed red until fixed.
- **Regressions caught by existing suites and fixed.** T6b goldens caught dimmed controls under open modals/menus; Control Bay dropdown options were disabled by blanket disabling; T9a choice clicks and T6b Space pan caught the same path/focus side effect; OFF plugin-window caught the shared expected-Patch fork. Final suites pass.

## Automation-sync and settings-isolation follow-up

- **Value-only sync.** `PatchEditor::replace_patch_silently` compares the whole Patch shell (settings, metadata, exposed controls, cables, module structure/layout, and top-level unknown ignoring `clap_slots`) before touching revisions: exact repeats do nothing; value-only differences increment only `edit_revision`; structural/layout differences still increment `structure_revision` and the internal `layout_revision`. `PatchBay` layout sync uses `layout_revision`, so 200 automation ticks do not rebuild boxes, route caches, selection, open menus or active edits. The red real-plugin test at `a159326` failed with 200 structure bumps and a released Pitch Bend (`0.0`); the fixed test holds the bend and keeps structure flat apart from the one user-added Cable.
- **Gesture test.** A real-plugin test automates exposed slot 3 for exactly 200 timer ticks while the user drags Pitch Bend, drags a knob, creates a Cable, drags an envelope node, types `880` in a readout and leaves a context menu open. Its outcome matches a no-automation baseline for pitch hold/release, cutoff, Cable JSON, envelope attack, typed cutoff and menu persistence; idle redraw stays zero.
- **Pitch-Bend release semantics.** Release paths are bay/Inspector changes, dialogs/editors, user Undo/Redo shortcut, Open, focus loss, mouse release, explicit cancel and window close/shutdown. Undo/redo keeps ui-t6a's rule that Patch history is ignored during any mouse drag; `V14PatchBay` cancels the performance deck on the Undo/Redo shortcut before that guard, and mouse release always releases the bend. `test_deck_release` was left unchanged.
- **Settings isolation.** `user_settings_path()` accepts `PMO_SETTINGS_DIR`; when `PMO_SETTINGS_GUARD=1` is set it aborts rather than fall back to the real user folder. A shared doctest listener (`tests/support/settings_isolation.cpp`) gives every test case a fresh temporary directory and sets both variables; it is linked to plugin, UI, testhost and live-host test binaries (including Linux). `pmo-testhost` and `test_live_host` self-isolate when run directly. All acceptance scripts source `tests/acceptance/settings_env.sh`; CI validator steps create a temporary directory. Guard tests in `ui_T16` and `plugin_window` verify isolation/freshness. The stray real settings file created before isolation was left untouched (same mtime/size).

## Results on the follow-up commit

| Check | Result | Evidence |
|---|---|---|
| Follow-up red tests (`5854623`) | **13 cases, 4 passed, 9 failed, 537 failed assertions** before implementation | `followup-red.txt` |
| `ui_T16` | **21/21 passed**, 506,841 assertions (includes two settings-isolation guard cases and 200-tick real-plugin gesture coverage in `plugin_window`) | red/green run logs |
| Full Release ctest (ON default) | **177/177 passed**, 298.31s | `ctest.txt` |
| `plugin_window` ON | **23/23 cases, 16,269 assertions passed**; median 1.37ms / 1.45ms (budget 4ms) | `plugin-window-on.txt` |
| `plugin_window` OFF retained | **16/16 cases, 8,709 assertions passed**; median 1.73ms / 1.87ms (budget 4ms) | `plugin-window-off.txt` |
| Window evidence log | 21 lines: walkthrough sizes, dirty marks, automation, two-live, window/patch-bay frames, edit/control-bay, live-param, Mode Table/Wavetable, zero audio allocs, files, idle, meters, recipe, perf | `plugin-window-log.txt` |
| ASan+UBSan `-O1` touched tests | **13/13 passed** in 66.22s (`ui_T16`, `plugin_window`, `plugin_alloc`, `plugin_edits`, `ui_T17`, `ui_T6b`, `ui_T7`, `ui_T8`, `ui_T9a`, `ui_T9b`, `ui_T10`, `ui_T2a`, `standalone_audio_midi_host`) | `asan.txt` |
| `clap-validator` 0.4.1 on Release CLAP | **44 tests run, 36 passed, 0 failed, 0 warnings, 8 skipped** | `clap-validator.txt` |
| Linux `pc-check t/ui-t6b` | **success** at `26ecbfe`; 176/176 passed, build 12s, test 533s | `pc-check.txt` |
| External/audio tests | `t16_alloc`: 90,000 blocks / 60 edits / 0 audio-thread allocs; `t16_edit`: gain 0.25 through cable, first diff at edit block; `t16_controlbay`: 0.25→0.7071; `t16_idle`: extra frames 0, 60-Module best 0.391ms / median 0.402ms (limit 2ms); `t16_files`: render bit-identical, save round-trip and error text | `plugin-window-log.txt` |

## Reviewed images

Refreshed from the final real OpenGL plugin-window walkthrough at 2x backing scale: `t16_walkthrough_light_1344x756.png`, `t16_walkthrough_light_800x500.png`, `t16_walkthrough_scale200_1344x756.png`, `t16_walkthrough_scale200_800x500.png`, `t16_walkthrough_scale75_800x500.png`, `t16_walkthrough_scale150_800x500.png`, `t16_walkthrough_scale100_*.png`, `t16_walkthrough_dark_800x500.png`, `t16_walkthrough_dark_1344x756.png`, `t16_patch_bay.png`, `t16_window_new.png`, `t16_meter_window.png`. Reviewed light/dark tokens, PRESET disabled tooltip, two-row top bar at narrow/high scale with no overlap or clipping, Settings scroll at 200% in 800x500, real Module boxes without overlap, deck and meters.

## Not verified and keyboard limits

- Standalone **app bundle** still cannot build here because `/usr/bin/ibtool` needs full Xcode; the fake-host `standalone_audio_midi_host` test passes. No physical audio or microphone device was opened.
- The single scripted keyboard-only path covers add Module, set value, toggle Inspector, switch bays and save. Keyboard-only cannot draw or re-patch Cables, open right-click context menus, or edit the top-bar file path/Open workflow without mouse text focus; keyboard paths elsewhere remain covered piecewise by T3/T6b/T7/T8/T10/T17.
- Mac timings are local Apple Silicon; Linux CI verifies function and its own benchmarks only.
