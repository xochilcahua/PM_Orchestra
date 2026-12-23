# T6b Patch Bay menus, shortcuts and switch-over API

Headers: `shell/ui/patchbay/menus.h`, `shell/ui/patchbay/shortcuts.h`, `shell/ui/patchbay/history_bindings.h`, plus additions to `shell/ui/patchbay/patchbay.h`, `shell/ui/inspector/inspector.h`, `shell/ui/controlbay/controlbay.h`, `shell/ui/chrome/app.h`, `shell/ui/chrome/inspector_shell.h`, `shell/ui/modetable/mode_table_editor.h` and `shell/ui/wavetable/wavetable_picker.h`.

## Menus and Add-Module modal (`menus.h`, `patchbay.h`)

`PatchBay::set_history(PatchHistory*)` and `PatchBay::set_commands(PatchCommands*)` connect the new view to undo and commands; `PatchBay::module_info(uint32_t)` exposes the real Registry entry for shortcut checks. `PatchBay::open_add_module_modal(CanvasPoint screen, bool connect = false, CableDragAnchor anchor = {})`, `add_module_modal_open()`, `context_menu_open()`, `close_context_menu()`, `close_add_module_modal()`, `context_menu_items()`, and `set_module_menu_extension(std::function<void(std::vector<MenuItem>&, uint32_t)>)` expose the menus. `PatchMenuController` in `menus.h` builds the canvas, Module, port and Cable menus and the searchable Add-Module modal from the real Registry and palette groups.

Canvas menu: `ADD MODULE...` (TAB), `AUTO-ARRANGE ALL` (SHIFT+A), `ARRANGE SELECTED (N)` (A), `UNDO` (CTRL+Z), `REDO` (CTRL+SHIFT+Z). Module menu: `OPEN <TITLE> EDITOR` (I / DBL-CLICK) when the real Module has an editor, `CYCLE VIEW DENSITY`, `DUPLICATE` (SHIFT+D / ALT+DRAG), `DELETE` (BACKSPACE / X, danger); the extension hook runs after the default items so T17 can add Bypass without changing the builder. No Bypass item or D shortcut exists in T6b. Port menus offer `DISCONNECT <OUTLET>` per attached Cable, `DISCONNECT ALL (N)` for multiple Cables on an Inlet/Parameter, and `DISCONNECT N CABLE(S)` on an Outlet; an unattached port opens no menu. Cable menu: `INSPECT CABLE (×AMOUNT)` and `DISCONNECT CABLE` (danger). Add-Module modal uses T2b `draw_add_module_modal`: grouped real Modules, searchable title or group, `NO MATCHING MODULES`, Up/Down/Enter/Esc/Tab/click, and add-and-connect filtering when opened from an empty wire drop. Menus draw in a full-viewport overlay and clamp inside the window.

## Shortcuts (`shortcuts.h`)

```cpp
enum class PatchShortcutAction { None, AddModule, Undo, Redo, Copy, Paste, OpenEditor, CloseEditor,
  Delete, Duplicate, Grab, ArrangeSelection, SelectAll, ArrangeAll, FitView, Escape,
  BayControl, BayPatch, BayPreset, CyclePrevBay, CycleNextBay };

struct PatchShortcutInput {
  bool text_input = false, ctrl = false, shift = false, alt = false, super = false;
  bool patch_bay_active = true, editor_open = false, modal_open = false, menu_open = false;
  bool preset_enabled = false, has_selection = false, selected_cable = false;
  bool has_clipboard = false, primary_has_editor = false, can_undo = false, can_redo = false;
  size_t selected_count = 0;
  int current_bay = 1;
};

struct PatchShortcutResult { bool handled = false; bool prevent_default = false; PatchShortcutAction action = PatchShortcutAction::None; };
PatchShortcutResult match_patch_shortcut(int imgui_key, const PatchShortcutInput& input);

struct PatchShortcutContext {
  PatchEditor* editor = nullptr;
  PatchHistory* history = nullptr;
  PatchCommands* commands = nullptr;
  PatchBay* bay = nullptr;
  bool patch_bay_active = true;
  bool preset_enabled = false;
  std::function<bool()> editor_open;
  std::function<void()> close_editor;
  std::function<void(uint32_t)> open_editor;
  std::function<void(int)> switch_bay;
  std::function<void()> toggle_inspector;
  std::function<void(std::string_view)> status;
};
bool handle_patch_shortcuts(PatchShortcutContext& context);
```

`match_patch_shortcut` returns no handled action when `text_input` is true (matching ImGui `WantTextInput`), when a modal or context menu is open, or for keys the plugin does not use (Space, D alone, function keys and other letters). `Tab` opens Add-Module; `Ctrl/Cmd+Z`, `Ctrl/Cmd+Shift+Z` and `Ctrl/Cmd+Y` undo/redo; `Ctrl/Cmd+C/V` copy/paste selected Modules; `I` opens the selected Module's editor when it has one and `U` closes it; `N` and `]` toggle Inspector through Chrome App; Backspace/Delete/X delete the selected Cable or Modules; `Shift+D` duplicates; `G` grabs; `A` arranges a multi-selection or selects all; `Shift+A` arranges all; `Home` fits; `Esc` closes menus/dialogs/editor or clears selection; `1/2/3` and `Ctrl/Cmd+1/2/3` switch bays and `,`/`.` cycle enabled bays. `D` alone, Space and unknown keys return unhandled so they reach the host. Space panning stays canvas-local and does not consume the key.

## History wiring

- `PatchBay` records one step for Parameter/Choice edits, density, `MOVE MODULE(S)` on module drag commit, `CONNECT CABLE`, `RE-PATCH CABLE`, `DISCONNECT CABLE`, and menu/delete/arrange/starter commands through `PatchCommands`. A grab uses the T6a `GRAB MOVE` record and does not relabel it.
- `InspectorPanel::set_history(PatchHistory*)` records `EDIT <PARAM>`, `CHANGE <PARAM>`, `RESET <PARAM>`, `EXPOSE/UNEXPOSE <PARAM>`, `EDIT CABLE AMOUNT`, `DISCONNECT CABLE`, `CHANGE SLOT`, `RENAME CONTROL`, `RENAME GROUP`, `CHANGE WIDGET`, `CHANGE CURVE`, `TOGGLE VISIBLE`, and `REMOVE FROM CONTROL BAY`. One inline drag records once at drag start.
- `ControlBayView::set_history(PatchHistory*)` records knob/fader/tick drags once at drag start, Choice edits, `EDIT ENVELOPE` / `BEND ENVELOPE` / typed Envelope cell edits, and LFO rate/shape/sync/division edits.
- `PatchSettingsBinding` (`history_bindings.h`) wraps `draw_patch_settings`: `on_before_change` records `EDIT PATCH SETTINGS`, `on_change` writes the mutated settings into the Patch through `PatchEditor::replace_patch` so shell settings sync and undo restore work.
- `chrome::App::set_history(PatchHistory*)` wraps successful `open_file()` loads in a `PatchHistory::group` named `OPEN <FILE>`; failed opens add no entry. Starter loading stays one `LOAD STARTER ...` step through `PatchCommands`.
- `ModeTableEditor::set_history` and `WavetablePicker::set_history` record `EDIT MODE TABLE` / `SELECT WAVETABLE` / `IMPORT WAVETABLE` before writing data.

## Tooltips and switch-over

`chrome::InspectorShellState` carries `TooltipState tooltip`; the handle shows `Collapse Inspector (N)` when open and `Expand Inspector (N)` when collapsed. `chrome::AppState` carries `unsaved_tooltip`; hovering `topbar/unsaved` shows `Unsaved changes`; tooltips draw in the foreground draw list so they stay above the bay host (`topbar/unsaved_tooltip`). `App::draw` now wraps `draw_bay` in an internal full-viewport bay host window so the TAD canvas receives hover/input in the real plugin as well as tests. `chrome::App::set_inspector_content(std::function<InspectorContent()>)` lets the v14 window place the real T7 Inspector inside the T3 shell.

`PMO_UI_V14_CHROME=ON` in `shell/gui/plugin_gui.cpp` now draws the T6b window: `chrome::App` owns the new TAD `PatchBay`, `PatchHistory`, `PatchCommands`, `InspectorPanel` (with Patch Settings binding) and routes Modal/Wavetable editor opening through `ModeTableEditor`/`WavetablePicker`; the old `Patchbay` stays compiled and usable under the default OFF flag and remains the fallback. The old Patch Bay function mapping is in `evidence/ui-v14/T6b/old-functions.md`.

## Tests

`tests/ui/T6b/` holds shortcut matrix and guard tests, menu/modal interaction tests, history wiring across Patch Bay/Inspector/Cables/Control Bay/settings/Open/Starter, editor opening after switch-over, tooltips, reviewed goldens plus 100-Module frame and idle-redraw checks.
