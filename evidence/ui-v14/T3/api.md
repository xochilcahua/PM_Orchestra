# T3 app chrome API

Headers live under `shell/ui/chrome/` and are included as `<chrome/...>`. Library `pmo_chrome` links `pmo_tad`, `pmo_patchbay`, `pmo_gui_harness` and `pmo_build_flags`. All coordinates are logical pixels and all sizes, colours, fonts and icons come from `tad/tokens.h`, `tad/theme.h`, `tad/font.h` and `tad/icons.h`.

`shell/ui/tad/popups.h` `draw_switcher` has no per-segment disabled state and always uses equal segment widths. The bay navigation switcher in `chrome/switcher.*` is the chrome-specific component from the ticket file list: it uses the prototype's natural segment widths and disables the PRESET segment until T15. Buttons, icon atlas, tooltips and theme come from `shell/ui/tad`.

## switcher.h

- `enum class Bay : int { Control = 0, Patch = 1, Preset = 2 }`; `const char* bay_label(Bay)` returns `CONTROL`, `PATCH`, `PRESET`.
- `struct BaySwitcherState { int active = 1; bool preset_enabled = false; }`.
- `struct BaySwitcherResult { bool changed = false; bool blocked = false; }`.
- `float bay_switcher_height(const Theme&)`: `ceil(line_h(Label)) + 10*s + 2*border*s` (27 at 100%).
- `float bay_switcher_width(const Theme&, const FontSet&)`: outer border 2 plus each segment's uppercase text width at Label mono bold plus 24 px horizontal padding, plus a 1 px right border on the first two segments.
- `BaySwitcherResult draw_bay_switcher(const char* id, const Rect& rect, BaySwitcherState&, const Theme&, const FontSet&)`. Registers `<id>` and `<id>/seg/0..2`. Active segment uses `button_primary_*`; inactive uses `button_secondary_*`; hover uses `surface_elevated`. When `preset_enabled` is false the PRESET segment is drawn at 42% opacity against `panel` and ignores pointer and keyboard input, setting `blocked=true` when clicked. Enabled segments activate by click, Enter or Space. Returns `changed=true` when `active` changes.

## alert.h

- `enum class AlertKind { Error, Warning }`.
- `struct AlertState { bool visible = false; AlertKind kind = AlertKind::Error; std::string message; }`.
- `void show_alert(AlertState&, AlertKind, std::string_view)`, `void clear_alert(AlertState&)`.
- `float alert_banner_height(const Theme&)`: `ceil(line_h(Micro)) + 4*s + 2*border*s + 14*s + border*s` (35 at 100%).
- `struct AlertResult { bool dismissed = false; }`.
- `AlertResult draw_alert_banner(const char* id, const Rect& rect, const AlertState&, const Theme&, const FontSet&)`. Registers `<id>` (banner), `<id>/icon`, `<id>/message`, `<id>/dismiss`. Fills `panel`, draws the 1 px bottom border and text/icon in `status.error` or `status.warning`, uses 14 px `ui/error` or `ui/warning` icon, ellipsizes the message inside the free width, and draws the DISMISS button (micro mono bold, 1 px current-colour border, padding 2 by 6, right inset 16). Click, Enter or Space on the dismiss button returns `dismissed=true`.

## inspector_shell.h

- `struct InspectorShellState { bool open = true; InspectorBehavior behavior = InspectorBehavior::Overlay; }`.
- `struct InspectorContent { float tabs_height = 0; std::function<void(const Rect&)> draw_tabs; std::function<void(const Rect&)> draw_content; }`.
- `struct InspectorShellResult { bool toggled = false; bool handle_hovered = false; }`.
- `Rect inspector_shell_rect(const Rect& workspace, bool open, InspectorBehavior, float scale = 1.0f)`: right aligned in `workspace`; width `inspector_width` (280) open or `inspector_collapsed_strip` (12) collapsed, times `scale`.
- `Rect inspector_stage_rect(const Rect& workspace, bool open, InspectorBehavior, float scale = 1.0f)`: full workspace for `Overlay`; workspace minus shell width for `Reflow`.
- `Rect inspector_handle_rect(const Rect& workspace, bool open, InspectorBehavior, float scale = 1.0f)`: 22 by 28 times `scale`, right edge on the shell's left edge, vertically centred in `workspace`.
- `InspectorShellResult draw_inspector_shell(const char* id, const Rect& workspace, InspectorShellState&, const Theme&, const FontSet&, const InspectorContent& = {})`. Registers `<id>` (shell rect), `<id>/shadow`, `<id>/handle`, and while open `<id>/body`, `<id>/tabs` when `tabs_height > 0`, `<id>/scroll`. Draws the 4 px (open) or 3 px (collapsed) shadow strip one pixel left of the shell in `shadow_offset`, the shell `panel` fill and 1 px `border` left edge, and the handle in `panel` with top/left/bottom border and a -2,2 `shadow_offset` shadow. The handle triangle points right when open and left when collapsed. Handle click, Enter or Space toggles `state.open` and returns `toggled=true`.

## topbar.h

- `enum class ToastKind { Info, Error, Warning }`.
- `struct TopbarState { std::string patch_name = "NO PRESET"; bool unsaved = false; std::string toast; ToastKind toast_kind = ToastKind::Info; int bay = 1; bool preset_enabled = false; char* file_path = nullptr; int file_path_size = 0; }`.
- `struct TopbarResult { bool bay_changed = false; bool preset_blocked = false; bool open_clicked = false; bool save_clicked = false; bool file_path_changed = false; }`.
- `float topbar_height(const Theme&)`: `space.topbar_height * scale` (44 at 100%).
- `TopbarResult draw_topbar(const char* id, const Rect& rect, TopbarState&, bool inspector_open, const Theme&, const FontSet&)`. Registers `<id>` (`topbar`), `<id>/brand`, `<id>/divider`, `<id>/name`, `<id>/unsaved` when unsaved, `<id>/toast` and `<id>/toast/icon` when error toast, `<id>/bay` and `<id>/bay/seg/0..2`, and `file/path`, `file/open`, `file/save`. Top bar is 44 high, padding 16, gap 12, `panel` fill, 1 px `border` bottom edge and the 3 px `shadow_offset` strip one pixel below the bar from x 0 to width minus inspector open/collapsed shadow inset. Brand badge: `PM ORCHESTRA` in 11 px UI semibold on `badge_bg`/`badge_text`, 5 by 10 padding and 2,2 element shadow. Divider 1 by 18 in `border_subtle`. Patch name: uppercase 13 px UI semibold `ink`, clipped with ellipsis to at most 300 px and remaining space, followed by a 6 px `accent` circle when unsaved. Toast: 10 px mono semibold uppercase, padding 3 by 8, 1 px border, `bg` fill; Error and Warning use `status.error`/`status.warning` border and text, Error adds the 12 px `ui/error` icon. File path: 24 px `ImGui::InputText` styled with `panel`/`surface_elevated`/`border`/`ink`/`accent` and mono label font, registers `file/path`. Open and Save are compact TAD `draw_button` controls (`file/open` secondary, `file/save` primary). Right side: toast then bay switcher, right aligned 16 from the edge. Layout shrinks the file path first, then name and toast, so every rectangle stays inside the bar at 800x500; text is ellipsized rather than clipped.

## app.h

- `struct AppState { int bay = 1; bool inspector_open = true; bool preset_enabled = false; AlertState alert; std::string toast; ToastKind toast_kind = ToastKind::Info; float toast_remaining = 0; std::array<char, 512> file_path{}; }`.
- `class App` owns one `PatchEditor&` and `AppState`. Methods:
  - `explicit App(PatchEditor&)`; `AppState& state()`, `const AppState& state() const`.
  - `void set_file_path(std::string_view)`, `std::string file_path() const`.
  - `void set_on_loaded(std::function<void()>)` called after a successful open.
  - `bool open_file()` and `bool save_file()` implement the existing canonical Patch file path: read/write the `file_path` buffer, call `PatchEditor::load`/`save`, leave the Patch untouched on invalid load, show `Cannot open <path>` / `Cannot write <path>` on I/O errors and `load_patch`'s exact error on invalid files, set `PatchEditor::message`, show an Error alert and Error toast, and on success update the saved revision and show `OPENED <NAME>` / `SAVED <NAME>`.
  - `bool unsaved() const` compares the current `PatchEditor::edit_revision()` to the saved revision; first draw adopts the current revision as saved.
  - `void mark_saved()`, `void show_alert(AlertKind, std::string_view)`, `void dismiss_alert()`, `void show_toast(std::string_view, ToastKind = ToastKind::Info)`, `void clear_toast()`, `bool update(float seconds)` (counts the 2.4 s toast lifetime and returns true when the toast expires).
  - `void select_bay(Bay)` ignores Preset when `preset_enabled` is false; `Bay bay() const`; `bool inspector_open() const`; `void toggle_inspector()`; `void set_inspector_open(bool)`.
  - `Rect workspace_rect(float width, float height, const Theme&) const` and `Rect stage_rect(float width, float height, const Theme&) const`.
  - `void draw(const Theme&, const FontSet&, float width, float height, const std::function<void(const Rect& stage)>& draw_bay = {})`. Draws bay stage callback first, then the Inspector shell overlay/reflow window, alert banner window, and top bar window along with the header shadow. Keyboard `N` and `]` toggle Inspector when no text field owns focus. Clicks on Open/Save call `open_file`/`save_file`; Preset clicks stay disabled. Registers `alert`/`alert/dismiss`/`file/message` when an alert is visible, `inspector`/`inspector/handle`, and all top bar names.
- Patch name comes from `Patch::name`; absent/empty shows `NO PRESET`.
- `PMO_UI_V14_CHROME` CMake option (default OFF) is the one switch-over flag: `shell/gui/plugin_gui.cpp` keeps the old top bar/file bar and view buttons when it is OFF, and uses `chrome::App` over the unchanged old bay bodies when ON. Both paths stay compiled and tested.

## Tests and evidence

`tests/ui/T3/` holds component interaction and layout/colour tests, real-fixture file open/save tests, idle redraw, and reviewed goldens at 800x500 and 1344x756, 1x/2x in light plus one dark 800x500 1x sample. Evidence copies and gate logs live in `evidence/ui-v14/T3/`. `tests/ui/T3/test_fixture_modules.cpp` registers the existing test modules used by `tests/ui/fixtures/three.json`; no invented Patch data is used.
