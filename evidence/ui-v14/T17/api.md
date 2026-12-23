# T17 Bypass controls API

Headers: `shell/ui/patchbay/bypass.h`, `shell/ui/patchbay/patch_editor.h`, `shell/ui/inspector/bypass.h`, `shell/ui/patchbay/menus.h`, `shell/ui/patchbay/shortcuts.h`, `shell/ui/controlbay/deck.h`, `shell/gui/v14_patchbay.h`, plus `core/include/pmo/engine.h`.

## Engine rule query

`bool pmo::can_bypass(std::string_view type)` in `core/include/pmo/engine.h` (defined in `core/src/engine/live_edit.cpp`) returns whether `type` has a bypass rule that is neither `Forbidden` nor `Unset`. All 27 built-in Modules answer true except `audio_in`, `audio_out`, `note_in` and `voice_mix`.

## Patch editor and bypass helpers

```cpp
bool PatchEditor::set_bypass(uint32_t id, bool bypass);
```

`PatchEditor::set_bypass` validates the Module and its real bypass rule, stores the optional saved `bypass` field, increments the structure and edit revisions once and notifies `Edit{Edit::Structure, id, {}, bypass ? 1.0 : 0.0}`. Setting an existing identical value returns true without a revision change. Unknown Modules and forbidden types return false and set `message_`.

```cpp
struct BypassToggle { bool changed; bool bypassed; std::size_t count; std::string module; std::string message; };
bool module_can_bypass(const PatchEditor&, uint32_t module);
std::string bypass_module_label(const PatchEditor&, uint32_t module);
BypassToggle toggle_bypass(PatchEditor&, PatchHistory*, const std::set<uint32_t>& modules);
std::set<std::size_t> bypassed_cables(const Patch&);
```

`toggle_bypass` considers only selected Modules with a real bypass rule, reads the current values, decides one target (all selected bypassable Modules become bypassed unless all were already bypassed) and writes them through one `PatchHistory::group` named `BYPASS MODULE(S)` or `ENABLE MODULE(S)`. It returns the upper-case toast (`BYPASSED VCA`, `ENABLED 2 MODULES`, ...). `bypassed_cables` lists Cable indices whose source or target Module is bypassed. `module_can_bypass` is the Editor-side wrapper on `pmo::can_bypass`.

## Inspector bypass row

```cpp
std::function<float(uint32_t, float, float, float, const Theme&, const FontSet&)> make_bypass_row(
    PatchEditor&, PatchHistory* = nullptr, std::function<void(std::string_view)> toast = {});
```

The returned hook matches T7's `InspectorHooks::bypass_row`. It draws the `inspector/bypass` row (`STATE:`, checkbox `inspector/bypass/check` labelled `BYPASS (D)`) after the Parameter table, uses `toggle_bypass` for one Module and shows `toast` on change. Forbidden Modules keep the row checkbox disabled and cannot edit history. `V14PatchBay` installs this hook with the same `PatchHistory` and App toast used by the rest of the window; T7's custom hook override still works.

## Menus and shortcuts

`PatchMenuController::open_module` now places `BYPASS MODULE` or `ENABLE MODULE` (shortcut `D`) before `CYCLE VIEW DENSITY` for bypassable Modules; forbidden Modules omit it. `SIMULATE MODULE ERROR`, `CLEAR ERROR STATE` and `set_module_error_provider` were removed; real session error state set through `PatchBay::set_module_error` remains.

`PatchShortcutAction` adds `ToggleBypass`. Plain `D` while the Patch Bay is active, no text field, modal, menu or editor is open, and at least one Module is selected calls `toggle_bypass` on the selected Modules; it is unhandled when no eligible Module changes, so unused keys reach the host. `Shift+D` remains Duplicate.

## Bypassed box and Cables

The Module box keeps the grey header (`border_subtle`), disabled border, flat shadow, `BYPASS` tag, no selected dot and muted error bar. Ports, Parameter controls and their labels keep normal contrast and Parameters stay editable. `draw_cable_layer` takes an optional `const std::set<std::size_t>& bypassed_cables`; a Cable touching a bypassed Module draws at 25% cable colour over `bg_canvas` unless selected or highlighted.

## Control Bay history and window wiring

```cpp
void draw_performance_deck(..., const Theme&, const FontSet&, PatchHistory* history = nullptr);
void V14PatchBay::attach_controlbay(ui::ControlBayView&);
```

`controlbay.cpp` passes `ControlBayView`'s history into `draw_performance_deck`. The Master tick slider records `EDIT MASTER GAIN` on `on_before_change` (once per drag) before its Parameter write; the Limiter checkbox records `EDIT SAFETY LIMITER` before `PatchEditor::set_safety_limiter`. Pitch Bend, Mod Wheel and Expression only call `LiveControllers` and never enter `PatchHistory`. `V14PatchBay::attach_controlbay` sets `ControlBayView::set_history(&history_)`; `shell/gui/plugin_gui.cpp` calls it in the `PMO_UI_V14_CHROME=ON` path, so the deck uses the same `PatchHistory` as the Patch Bay, Inspector and App undo.

## Tests

`tests/ui/T17/` contains rule/editor/save tests, box/cable/Parameter look tests, menu/D/Inspector interaction tests, real `V14PatchBay` + `ControlBayView` composition history tests, goldens and idle-redraw. `tests/test_plugin_edits.cpp` adds the live real-plugin C2 crossfade and save/reload bypass test. `tests/ui/T6b/test_menus.cpp` drops the old no-bypass assertion and checks the new menu item and absent error simulation.
