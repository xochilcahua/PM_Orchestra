# T7 Inspector API

Headers live under `shell/ui/inspector/` and are included as `<inspector/...>`. Library `pmo_inspector` links `pmo_tad`, `pmo_patchbay`, `pmo_controlbay`, `pmo_gui_harness` and `pmo_build_flags`; it does not link `pmo_chrome`. The panel draws inside the Inspector shell from T3: callers pass `InspectorPanel::content(theme, fonts)` as the `InspectorContent` of `chrome::draw_inspector_shell`. All rectangles are logical pixels; all colours, fonts, strokes, icons and spacing tokens come from `shell/ui/tad`. `T7` does not change `shell/gui/plugin_gui.cpp`; the old view stays the default.

TAD has no borderless inline value control matching the prototype's `.tad-inline-value-btn` (drag, double-click/Backspace reset, Enter typed entry). T7 draws that control in `params_tab.cpp` with `Theme`, `FontSet`, `tad/format.h` (`format_spec_value`, `parse_user_typed_value`, `val_to_norm`, `norm_to_val`) and ImGui primitives; it does not copy any TAD widget implementation. Everything else uses TAD widgets: `draw_dropdown`, `draw_stepper`, `draw_switcher`, `draw_checkbox`, `draw_button`, `draw_tick_slider`.

## `expose.h`

```cpp
struct ParamFormat {
  ValueSpec spec;
  double to_display = 1.0;
  double to_engine = 1.0;
};
ParamFormat make_param_format(const ParamInfo&);
std::string format_param_value(const ParamInfo&, double engine_value);
bool parse_param_value(const ParamInfo&, std::string_view text, double& engine_value);
bool is_param_disabled(const PatchEditor&, uint32_t module, std::string_view param);

struct ExposedDefaults {
  std::string group;
  ControlWidget widget = ControlWidget::Knob;
  ControlCurve curve = ControlCurve::Linear;
  bool visible = true;
};
std::string module_effective_label(const PatchEditor&, uint32_t module);
ExposedDefaults exposed_defaults(const PatchEditor&, const ExposedControl&);
const char* control_widget_name(ControlWidget);
const char* control_curve_name(ControlCurve);

struct ExposeResult { bool ok = false; int slot = -1; std::string error; };
ExposeResult expose_param(PatchEditor&, uint32_t module, std::string_view param);
bool unexpose_param(PatchEditor&, uint32_t module, std::string_view param);
bool set_exposed_group(PatchEditor&, int slot, std::string_view group);
bool set_exposed_widget(PatchEditor&, int slot, ControlWidget widget);
bool set_exposed_curve(PatchEditor&, int slot, ControlCurve curve);
bool set_exposed_visible(PatchEditor&, int slot, bool visible);
```

`make_param_format` maps real `ParamInfo::unit` to `ValueSpec`: `Plain` keeps the value; `Decibels` uses `dB`; `Seconds` uses `s / ms`; `Hertz` uses `Hz`; `Semitones` uses `Semitones` with `Hz` display; the real Wavetable Fine range (`Unit::Semitones`, `-1..1`) displays in cents (`to_display = 100`, `to_engine = 0.01`, `display_unit = "cents"`); `Choice` lists the real `options`. `format_param_value` formats the engine value with that spec; `parse_param_value` parses typed text with `parse_user_typed_value`, rejects NaN and out-of-range input and returns the engine value.

`is_param_disabled` uses real Module type ids, real Choice indices and real Patch data (D28): Strike `length` disabled at model 0 (Mallet); Filter `gain` disabled unless response is 6, 7 or 8 (Bell, Low Shelf, High Shelf); Drive `crush` disabled unless model is 6 or 7 (Bit Crush, Rate Crush); LFO `division` / Delay `division` disabled unless `sync` is 1 (Tempo); LFO `rate` / Delay `time` disabled when `sync` is 1; Modal `b_ratio` and `coupling` disabled when the Patch Module has no non-empty `table_b` in its `data`.

`module_effective_label` returns the saved Module `label` when present, else the real `ModuleInfo::label`, else the type id. `exposed_defaults` applies C1 defaults: `group` = effective Module label; `widget` = saved enum or (`dropdown` for a Choice Parameter, `knob` otherwise); `curve` = saved enum or `Linear`; `visible` = saved bool or true. Unknown `widget_raw`/`curve_raw` values keep the default until edited.

`expose_param` calls `PatchEditor::expose`, returning the first free slot 0–63 or the PatchEditor error (`That Parameter is already exposed.`, `All 64 Control Slots are in use. Unexpose a Parameter first.`). `unexpose_param` calls `PatchEditor::unexpose`. `set_exposed_group/widget/curve/visible` delegate to `PatchEditor::set_exposed_group/widget/curve/visible`, which set the C1 field (clearing `widget_raw`/`curve_raw` when setting an enum) and notify `Edit::PatchOnly` with the slot; T6a records undo at those setters. `PatchEditor::replace_patch` notifies `Edit::Loaded` for whole-Patch replacement (starter Patches); the shell's own document sync uses the explicitly named `PatchEditor::replace_patch_silently`.

## `params_tab.h`

```cpp
struct InspectorHooks {
  std::function<void(uint32_t)> open_editor;
  std::function<void(std::string_view)> error;
  std::function<void(std::string_view)> toast;
  std::function<float(uint32_t module, float x, float y, float width, const Theme&, const FontSet&)> bypass_row;
  std::function<void(const gui::Rect&)> draw_patch_tab;
  std::function<void(const gui::Rect&)> draw_settings_tab;
};
enum class InspectorBay { Patch, Control };
enum class InspectorTab { Parameters, Patch, Settings };
struct InspectorState {
  InspectorBay bay = InspectorBay::Patch;
  InspectorTab tab = InspectorTab::Parameters;
  int selected_cable = -1;
  std::set<uint32_t> selected_modules;
  uint32_t open_editor_module = 0;
  std::string selected_param;
  int selected_control_slot = 0;
};
```

`InspectorHooks::bypass_row` is the clearly marked place for T17's bypass checkbox: T7 calls it with the selected Module id and the row top-left/width after the Parameter table and before the CONTROL row (the gap before it is already accounted for; the hook returns its height in logical pixels, or 0 to draw nothing). When the hook is empty nothing is drawn and no bypass control appears before T17.

`draw_params_tab(id, x, y, width, clip, editor, state, tab_state, hooks, theme, fonts, viewport)` draws the Patch Bay Inspector content and returns its total height. Selection priority: `selected_cable` (valid index) shows the Cable state; otherwise `open_editor_module` or a single selected Module shows the Module state; more than one selected Module shows `SELECTION` with `<N> MODULES`; otherwise the empty note. Registered names:

- Tabs: `inspector/tabs_switcher` and `/seg/0..2` (`PARAMETERS`, `PATCH`, `SETTINGS`, compact full-width TAD switcher; `tab` changes on click). `tabs_height(theme)` = `12 + compact switcher height + 12 + hairline`.
- Heading: `inspector/heading`; selection heading uses the same name.
- Module: heading left is the effective Module label uppercased, right is `BYPASS` when saved bypass is true else the real `ModuleInfo::group` uppercased. Editor button `inspector/open_editor` (`OPEN <TITLE> EDITOR (I)`, TAD primary compact, `editor` icon) appears only when `open_editor_module == 0` and the real type has an editor: `modal`→`MODES`, `wavetable`→`TABLE`, `compressor`→`BANDS`, `eq`→`CURVE`; Additive has no editor (D23). Clicking calls `open_editor(module)`.
- Parameter table: one row per real `ModuleInfo::params` in order, no copied sections. Row name `inspector/param/<id>` with `/key`, `/value`, `/badge/modulated`, `/badge/exposed`; non-Choice controls are `inspector/param/<id>/value` (and `/edit` while typing); Choice controls are `inspector/param/<id>/control` (TAD widget names below it). Key text is `LABEL:`, right-aligned, 88 px key column, 8 px gap, 5 px vertical padding, 1 px `border_subtle` bottom border. Modulated badge is a 5×5 accent diamond when a real Cable targets the Parameter; exposed badge is a 5×5 `panel`/`ink` square when the Parameter is exposed. Selected Parameter key uses `accent` and the bold mono font. Disabled rows use the `is_param_disabled` rule and faded controls. Choice mapping from real data: ≤3 options use compact TAD switcher when every label fits its equal segment (`label width <= segment width - 16 px`), otherwise TAD dropdown so no label is clipped (for example Analog Filter Model's `Transistor / Diode / Sallen-Key` becomes a dropdown); more options whose labels are consecutive whole numbers (`1..N`) use TAD stepper; other Choices use TAD dropdown. Non-Choice controls are the inline value control: drag 140 px (Shift 600 px) per full range, double-click/Backspace/Delete resets to the real `ParamInfo::def`, Enter opens typed entry, arrows/Home/End step/jump, invalid typed input shows `status_error` for 450 ms and leaves the value unchanged, Escape cancels. All edits call `PatchEditor::set_param`. Clicking the key or changing a value sets `state.selected_param`.
- Empty-parameter Module: note box `inspector/params_empty` with `This Module has no Parameters (ports only).`
- CONTROL row: `inspector/expose_row`, checkbox `inspector/expose` (`EXPOSE TO CONTROL`). It targets `selected_param` when valid for the Module, else the first real Parameter. Checking calls `expose_param`, reports `EXPOSED TO SLOT NN / 63` through `toast` on success or the PatchEditor error through `error` on failure; unchecking calls `unexpose_param` and reports `REMOVED FROM CONTROL BAY`.
- Cable: heading left `FEEDBACK CABLE` when the Cable closes a loop, else `SELECTED CABLE`; right `FEEDBACK`, `MOD` (targets a Parameter) or `AUDIO` (targets an Inlet). Rows `inspector/cable/from` (`FROM:`, `<MODULE>.<OUTLET>`) and `inspector/cable/to` (`TO:`, `<MODULE>.<INLET|PARAM>`). `inspector/cable_amount` is a TAD tick slider (label `CABLE AMOUNT`, range `-2..2`, default 1, step 0.05, centred, accent thumb) editing `PatchEditor::set_cable_amount`, which accepts both Inlet and Parameter Cables and notifies `Edit::Structure`. `inspector/disconnect_cable` is a TAD accent compact button `DISCONNECT CABLE` calling `PatchEditor::remove_cable`, clearing `selected_cable` and reporting `DISCONNECTED CABLE`.
- Multi/empty: `SELECTION` heading with `<N> MODULES`; empty note `inspector/empty` with `Select a Module or Cable to inspect Parameters, or open the PATCH tab for Patch Settings.`
- No layout spacing slider and no visualizer row or placeholder exists.

`cable_is_feedback(patch, index)` follows the prototype loop rule over the real Patch graph. `cable_kind_label` returns `FEEDBACK`, `MOD`, or `AUDIO`; `cable_from_text`/`cable_to_text` return the endpoint strings; `editor_title_for_module` returns the editor title or nullptr.

## `control_tab.h`

`draw_control_tab` selects `PatchEditor::exposed_in_slot(state.selected_control_slot)` or the first Exposed Control when the slot is not found. With none it draws the note `inspector/control_empty` and no fields. Otherwise it draws heading `inspector/control/heading` (`CONTROL: <LABEL>` and `NN / 63`), then the table rows and remove button:

- `inspector/control/source` `SOURCE:` — `<MODULE>.<PARAM>`
- `inspector/control/range` `RANGE:` — formatted min ` – ` formatted max
- `inspector/control/default` `DEFAULT:` — formatted real default
- `inspector/control/slot` `SLOT (00–63):` with TAD stepper `inspector/control/slot_stepper` (0–63). On change calls `PatchEditor::set_slot`; conflict or out-of-range reports the PatchEditor error through `error`, leaves the Patch unchanged and the stepper reverts; success updates `selected_control_slot`.
- `inspector/control/label` `LABEL:` with text input `inspector/control/label_input`; Enter or blur commits through `PatchEditor::set_label`, Escape cancels.
- `inspector/control/group` `GROUP:` with text input `inspector/control/group_input`; Enter or blur trims, uppercases, falls back to `MACRO` when empty, and commits `set_exposed_group` only when the normalized value differs from the shown value (so an absent group is not materialized by focus/blur alone). Escape cancels.
- `inspector/control/widget` `WIDGET:` with TAD dropdown `inspector/control/widget_control`: `DROPDOWN`, `SWITCHER` for a Choice Parameter; `DOT-RING KNOB`, `HAIRLINE FADER`, `TICK SLIDER` otherwise. Change commits `set_exposed_widget`.
- `inspector/control/curve` `CURVE:` with TAD dropdown `inspector/control/curve_control`: `LINEAR`, `LOG`, `EXP`. Change commits `set_exposed_curve`.
- `inspector/control/visible` `VISIBLE:` with TAD checkbox `inspector/control/visible_check` (`EXPOSED`); change commits `set_exposed_visible`.
- `inspector/control/remove` TAD accent compact button `REMOVE FROM CONTROL BAY`; click calls `unexpose_param` and reports `REMOVED FROM CONTROL BAY`.

No layout spacing slider and no visualizer row exists. `control_slot_label`, `control_source_text`, `control_range_text`, `control_default_text`, `control_heading_text` expose the displayed strings.

## `inspector.h`

`InspectorPanel(PatchEditor&)` owns `InspectorState`, `InspectorHooks`, per-tab widget state, scroll offset and the last error/toast strings. `state()`, `hooks()`, `last_error()`, `last_toast()`, `clear_messages()`, `content_height()` expose them. `report_error`/`report_toast` store the message and call the hooks when set. `tabs_height(theme)`, `draw_tabs(rect, theme, fonts)`, `draw_content(rect, theme, fonts)` and `content(theme, fonts)` draw the tab switcher and the scrolled content with `12 px` scroll padding, `12 px` gaps and an 8 px scrollbar when content exceeds the scroll rect. Wheel over the scroll rect scrolls. `PATCH` and `SETTINGS` tabs call `hooks.draw_patch_tab`/`hooks.draw_settings_tab` when set and draw nothing otherwise. No animation runs when idle.

Layout geometry from `styles/tad.css`: inspector scroll padding 12, flex gap 12; section heading 11 px UI semibold uppercase, padding-bottom 4, border 1; row grid 88 px + 8 px gap, padding 5 top/bottom, border 1 hairline; key 10 px mono, value 11 px mono semibold; compact controls 23.5 px high (line 13.5 + 8 padding + 2 border), stepper 24 px, checkbox 13.5 px line, text input 26.85 px (line 14.85 + 10 padding + 2 border), inline value 16.85 px (line 14.85 + 2 padding), compact button 23.5 px; note box padding 6×8, border 1, 10 px mono with 1.4 line height.

## Tests and evidence

`tests/ui/T7/` holds the test-first interaction, layout/colour, old-Patch, idle-redraw and reviewed golden tests with real Module fixtures generated by `make_fixtures.py`. Light goldens cover Patch module, Cable and Control pages at 800x500 and 1344x756, 1x and 2x; one dark 800x500 1x sample is kept. `tests/test_plugin_edits.cpp` (ctest `plugin_edits`) drives the real CLAP shell through `org.pmorchestra.live-probe/1`: Group/Widget/Curve/Visible edits, audio Cable Amount with click-free live sound and reload, and all three starter Patches save/reload/engine. Evidence and gate logs live in `evidence/ui-v14/T7/`.
