# T6b evidence: Patch Bay menus, shortcuts and switch-over

## What is implemented

- `shell/ui/patchbay/menus.{h,cpp}`: `PatchMenuController` draws the canvas, Module, port and Cable context menus, the T2b Add-Module modal from the real Registry and palette groups, and Add & Connect on empty wire drops. The Module menu has an extension hook; Bypass and `D` remain T17.
- `shell/ui/patchbay/shortcuts.{h,cpp}`: `match_patch_shortcut` and `handle_patch_shortcuts` implement Tab, Ctrl/Cmd+Z/Shift+Z/Y, Ctrl/Cmd+C/V, I/U, N/] (through Chrome App), Backspace/Delete/X, Shift+D, G, A/Shift+A, Home, Esc, 1/2/3, Ctrl/Cmd+1/2/3, comma/period, Space pan stays canvas-local. Text fields and open modals/menus guard all shortcuts; unused keys such as Space and `D` return unhandled.
- `shell/ui/patchbay/history_bindings.h`: `PatchSettingsBinding` wraps T8 `draw_patch_settings` with `EDIT PATCH SETTINGS` undo and writes settings through `PatchEditor::replace_patch`.
- History wiring: `PatchBay` records box Parameter/Choice edits, density, Module drag commit (`MOVE MODULE(S)`, with `GRAB MOVE` kept from T6a), `CONNECT CABLE`, `RE-PATCH CABLE`, `DISCONNECT CABLE`; `InspectorPanel::set_history` records inline drags once, typed entry, choices, reset, expose/unexpose, Cable Amount, disconnect and all Control fields; `ControlBayView::set_history` records knob/fader/tick drags, choices, Envelope node/curve/text edits and LFO edits once; `App::set_history` wraps a successful Open in `OPEN <FILE>` and failed Opens add nothing; `ModeTableEditor`/`WavetablePicker` record data edits. Starter load stays one `LOAD STARTER ...` step.
- `shell/ui/chrome/{app,inspector_shell,topbar}`: Inspector handle tooltip (`Collapse/Expand Inspector (N)`) and unsaved dot tooltip (`Unsaved changes`) added. `App::set_inspector_content` places the T7 Inspector in the T3 shell; `App::draw` wraps the bay in a full-viewport host window so the TAD canvas receives input; tooltips draw in the foreground draw list; `App::unsaved` compares saved text after revision changes so undo/redo back to saved content clears the dot.
- `shell/gui/v14_patchbay.{h,cpp}`, `shell/gui/plugin_gui.cpp`, `shell/gui/CMakeLists.txt`: with `PMO_UI_V14_CHROME=ON`, `V14PatchBay` draws `chrome::App` + TAD `PatchBay` + `InspectorPanel` (Patch Settings binding) and routes `ModeTableEditor`/`WavetablePicker` opening; the legacy `Patchbay` stays compiled and default under OFF. Old-function mapping is in `old-functions.md`.
- `shell/ui/tad/popups.cpp`: `draw_tooltip_box` draws in the foreground draw list so tooltips stay above the bay host.

## Reviewed images to show the owner (light)

At `evidence/ui-v14/T6b/`:

- `patchbay_modal_light_800x500_1x.png`, `patchbay_modal_light_1344x756_1x.png`
- `patchbay_module_menu_light_800x500_1x.png`, `patchbay_module_menu_light_1344x756_1x.png`
- `patchbay_canvas_menu_light_800x500_1x.png`, `patchbay_canvas_menu_light_1344x756_1x.png`
- `patchbay_tooltip_light_800x500_1x.png`, `patchbay_tooltip_light_1344x756_1x.png`

2x copies of each are also present; one dark sample is `patchbay_module_menu_dark_800x500_1x.png`. All were read back before committing as goldens. The Add-Module modal shows real Registry groups/search; the Module menu has no Bypass and shows debug/delete; the canvas menu shows Undo/Redo with the `UNDO: AUTO-ARRANGE ALL` toast; the tooltip page shows `Unsaved changes` beside the unsaved dot.

## Tests and measurements

`tests/ui/T6b/` has 18 cases, 595 assertions in Release: shortcut match matrix and window shortcut/bay/grab/arrange/fit/pan/text-guard tests; Add-Module search/keyboard/click/hidden-type tests; canvas/module/port/cable menus, extension hook, Escape/outside close and Add & Connect; history across Patch Bay/Inspector/Cables/Control Bay/Patch Settings/Open/Starter; editor opening after switch-over; tooltips; goldens at both sizes 1x/2x plus dark; 100-Module frame and idle-redraw checks.

- Frame (clean ImGui CPU frame, median of 9, Release, Apple M4 Pro): **0.08 ms** at 800x500, **0.19 ms** at 1344x756 against 4 ms budget (`BENCH t6b_frame_100`).
- Idle redraw: 0 changed draw hashes over 30 idle ticks.
- `ctest.txt`: full Release `ctest -j 3`, **174/174 passed** (282.62 s), including `ui_T6b` (18 cases), `plugin_alloc`, `plugin_window`, T2b–T10 UI tests and the `clap-validator`-compatible shell.
- `asan.txt`: ASan+UBSan `-O1` on touched tests (`tad_theme`, `ui_T2b`, `ui_T3`, `ui_T4b`, `ui_T5`, `ui_T6a`, `ui_T6b`, `ui_T7`, `ui_T8`, `ui_T9a`, `ui_T10`, `plugin_edits`, `plugin_alloc`): **13/13 passed** (53.93 s), no sanitizer reports.
- `clap-validator.txt`: `clap-validator 0.4.1` on `PM Orchestra.clap`: 44 run, **36 passed, 0 failed, 0 warnings, 8 skipped**.
- `pc-check.txt`: `scripts/agents/pc-check t/ui-t6b` on commit `a937c0a`: **success**, build 122 s, test 542 s (671 s total); Linux 174/174 tests passed, 100-Module frame/arrange medians within budget (T6b frame/arrange numbers in log).
- `red.txt`: committed failing test-first build before implementation.
