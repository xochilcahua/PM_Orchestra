# T17 evidence: Bypass controls and the joined window

`t/ui-t6b` now contains T17 on top of the joined `b/ui-5` (T6b, T9b, T3 and C2 fixes). Bypass is enabled only in the TAD Patch Bay, Inspector and shared composition; old views under `PMO_UI_V14_CHROME=OFF` keep their old Patch Bay/Control Bay and no bypass controls.

## What changed

- `pmo::can_bypass(std::string_view)` exposes the real C2 bypass-rule query (`core/src/engine/bypass_query.cpp`); `PatchEditor::set_bypass` writes the optional saved `bypass` field, rejects forbidden/unknown Modules and emits one `Edit::Structure` (so the Shell compiles and crossfades live).
- `shell/ui/patchbay/bypass.*` centralises eligible-Module filtering, one-undo-step multi-selection toggling (`BYPASS MODULE(S)` / `ENABLE MODULE(S)`), toasts and bypassed-Cable lookup.
- Module context menu has `BYPASS MODULE` / `ENABLE MODULE` (`D`) before density; `SIMULATE MODULE ERROR`, `CLEAR ERROR STATE` and the provider behind them are removed. Real session errors from `PatchBay::set_module_error` stay visible.
- Plain `D` toggles selected bypassable Modules through `PatchShortcutAction::ToggleBypass`; it is unhandled in text fields, modals, menus, editor-open, forbidden-only or empty selections. `Shift+D` remains Duplicate.
- Inspector gets the real `STATE: BYPASS (D)` checkbox row (`inspector/bypass`, `inspector/bypass/check`) through the T7 `bypass_row` hook; forbidden Modules keep it disabled. Multi-selection keeps the Selection heading with no checkbox.
- Bypassed appearance: disabled border, flat shadow, `border_subtle` header, `BYPASS` tag, no selected dot, muted error bar; Parameter controls, ports and labels keep normal contrast and Parameters stay editable. Cables touching a bypassed Module draw at 25% cable colour over the canvas unless selected/highlighted.
- `V14PatchBay` installs the Inspector bypass row and `attach_controlbay` sets the shared `PatchHistory` on `ControlBayView`; `shell/gui/plugin_gui.cpp` calls it in the `PMO_UI_V14_CHROME=ON` composition.
- `draw_performance_deck` records `EDIT MASTER GAIN` once at Master drag start and `EDIT SAFETY LIMITER` before Limiter changes; Pitch Bend, Mod Wheel and Expression never write history.

## Reviewed goldens

T17 new goldens (7) in `tests/ui/T17/golden/` and copied here: `patchbay_bypass_light_{800x500,1344x756}_{1x,2x}.png`, `patchbay_bypass_inspector_light_{800x500,1344x756}_1x.png`, `patchbay_bypass_dark_800x500_1x.png`. Each was read back: bypassed VCA has the grey header/border/tag, full-contrast GAIN knob, dim Cables from Audio In and to Audio Out; Inspector shows `STATE: BYPASS (D)` checked and fits inside the panel. 2x images remain crisp; dark uses the dark tokens.

T6b's 17 goldens under `tests/ui/T6b/golden/` were refreshed after T17 changed the intentional appearance/menu:
- Add-Module modal (4): the bypassed Modal Module #8 box body/ports are no longer washed out (T17 bypass look).
- Canvas menu (4): same bypassed Modal box in the background; menu unchanged.
- Tooltip (4): same bypassed Modal box behind the unsaved tooltip; tooltip unchanged.
- Module menu (4 light + 1 dark): added `BYPASS MODULE` (`D`) menu item plus the same box body/port change; menu stays inside the viewport.

T4b, T6a, T7, T9a and T9b goldens matched unchanged after the join (plus the intended T17 body/menu change is confined to T6b's bypassed fixture). All refreshed T6b images were read back with no clipping or overlap.

## Tests and gate

- `tests/ui/T17/`: 12 cases, 353 assertions. Covers all 27 Module bypass rules, `set_bypass` save/reload/Structure notification, box/cable/Parameter contrast and editing, menu/D/Checkbox toggles, multi-selection one-step undo, forbidden and text/menu guards, composition history for Master/Limiter vs controllers, goldens and 30-tick idle redraw 0.
- `tests/ui/T6b/test_menus.cpp` updated for the real `BYPASS MODULE` item and absence of error simulation.
- `tests/test_plugin_edits.cpp` adds a real CLAP plugin test: live `set_bypass` through the Shell crossfades 0.05→0.1 and back over the 5 ms equal-power ramp with max adjacent step ≤ 0.005, no click, and save/reload preserves bypass. `test_plugin_edits` is 6 cases, 5,867 assertions.
- Full Release `ctest -j 3` on `636e049`: **176/176 passed** (292.55 s) (`ctest.txt`).
- ASan+UBSan `-O1` on touched tests: **10/10 passed** (62.88 s; `ui_T4b`, `ui_T6a`, `ui_T6b`, `ui_T7`, `ui_T9a`, `ui_T9b`, `ui_T17`, `plugin_edits`, `plugin_alloc`, `module_bypass`), no sanitizer reports (`asan.txt`).
- `clap-validator 0.4.1` on `build/t6b-release/pm_orchestra_assets/PM Orchestra.clap`: 44 tests run, 36 passed, 0 failed, 0 warnings, 8 skipped (`clap-validator.txt`).
- `scripts/agents/pc-check t/ui-t6b` on `636e049`: **success**, Linux 175/175 tests passed (build 166 s, test 534 s; 176 includes macOS-only `plugin_window`) (`pc-check.txt`).
- Performance sanity from the Release T6b frame case: 100 Modules median **0.0795 ms** at 800x500 and **0.1924 ms** at 1344x756 (budget 4 ms); idle redraw 0 for T17/T6b.

## Plugin window tests ON vs OFF

OFF `build/t6b-release/tests/test_plugin_window`: **15/15 passed**. ON `build/t6b-v14/tests/test_plugin_window`: **3/15 passed, 12 failed** (`plugin-window-on.txt`); every failure is an old-view widget name or flow absent under the new chrome:

- `GL read-back screenshot shows named Patch Bay boxes`, `Patch Bay screenshot shows a musical Patch without overlaps`, `two instances draw and ObjC pugl classes are prefixed`, `pugl recipe and Delete in a text field keeps the Module`: old `PatchbayCanvas` `box/...`, `outlet/...`/`inlet/...`, `param/...` names.
- `an injected edit is heard in the render and the saved state matches`: old `outlet/Strike#2/Out` CIP drag names.
- `Control Bay slider edits the running Engine`, `live Parameter edit matches the exact Engine Slot render`: old `param/VCA#2/gain` and `view/controlbay` names; the new Control Bay has no old slider row.
- `Mode Table edit changes Modal with no step above -40 dB`, `Mode Table edit preserves the table_a and table_b wrapper`, `picking a factory Wavetable changes the Wavetable sound`: old `data/open/...` editor-mark flow.
- `no allocation on the audio thread during a scripted 30 s GUI session`: old `view/controlbay` name.
- `output meters show the stereo output next to the view switch`: old `meter` and `view/patchbay` names.

All 12 pass OFF; the three ON-passing cases are `open and save a Patch JSON file`, `idle redraw stops and 60 Modules render under 2 ms`, and `open and close 20 times leaks no GL objects or ImGui contexts`. No T17 composition test fails ON; the new `test_ui_T17` runs the same `V14PatchBay` + `ControlBayView` composition without Pugl.

## Not verified

- Actual OpenGL plugin-window interaction for every existing `plugin_window` test under `PMO_UI_V14_CHROME=ON`; see above list. OFF passes the existing window suite.
- Full cross-platform Linux `pc-check` details are in `pc-check.txt`; Mac timing numbers are not Linux timings.
- T16's remaining integration gate (full walkthrough/contrast/accessibility) is out of scope; this ticket verifies bypass and the joined Control Bay history path.
