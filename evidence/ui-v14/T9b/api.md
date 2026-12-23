# T9b Control Bay deck and switch-over API

The new Control Bay is `pmo::ui::ControlBayView`; the old `pmo::ui::ControlBay` stays compiled and usable for the old plugin-window path. T9b switches the v14 chrome Control bay stage in `shell/gui/plugin_gui.cpp` to `ControlBayView` and leaves the old top bar path untouched.

## deck.h

Header `<controlbay/deck.h>`, included by `<controlbay/controlbay.h>`. Library `pmo_controlbay` links `pmo_meter` publicly.

```cpp
namespace pmo::ui {

struct PerformanceDeckGeometry {
  Rect box, header, body, content;
  Rect controls;
  Rect pitch_bend, pitch_head, pitch_value, pitch_bar;
  Rect mod_wheel, mod_head, mod_value, mod_bar;
  Rect expression, expression_head, expression_value, expression_bar;
  Rect meters;
  Rect meter_l, meter_l_label, meter_l_segs;
  std::array<Rect, 14> meter_l_seg;
  Rect meter_r, meter_r_label, meter_r_segs;
  std::array<Rect, 14> meter_r_seg;
  Rect clip;
  Rect master_group, master;
  Rect limiter_group, limiter_led, limiter_check;
  float height = 0.0f;
  bool boxed = true;
};

struct PerformanceDeckState {
  bool clipped = false;
  bool dragging_pitch = false;
  bool dragging_mod = false;
  bool dragging_expression = false;
  float sent_pitch = 0.0f;
  float sent_mod = 0.0f;
  float sent_expression = 1.0f;
  ValueWidgetState master_slider;
};

float performance_deck_height(bool boxed, float width, const Theme& theme);
PerformanceDeckGeometry compute_performance_deck_geometry(const Rect& rect, bool boxed, const Theme& theme);
void draw_performance_deck(const char* id, const PerformanceDeckGeometry& geometry, PatchEditor& editor,
                           LiveControllers& controllers, const MeterFeed* meter, PerformanceDeckState& state,
                           const Theme& theme, const FontSet& fonts);
void cancel_performance_deck_drag(PerformanceDeckState& state, LiveControllers& controllers);

}
```

### Deck mode, height and geometry

- The deck is boxed for `Grid`, `Macro` and `Dense` layouts and slim for `Empty` and `Minimal`, as in the prototype `createPerformanceDeck` calls. `ControlBayLayout` gains `Rect deck; bool deck_boxed; float deck_height;`.
- All logical sizes multiply by `theme.scale()`. The deck spans the full content width (`stage.x0 + 24*s` to `stage.x1 - right_inset`), sits at the bottom of the root content (`deck.y1 = stage.y1 - 19*s`) and reserves height at the bottom of every T9a layout. The controls content rect `layout.content` ends one root gap above it: `content.y1 = deck.y0 - 20*s`. `content.y0 = stage.y0 + 19*s`, `content.x1 = stage.x1 - (inspector_open ? 300 : 24)*s` are unchanged.
- Boxed insets: 1 px border each side, 30 px header, 12 px vertical and 18 px horizontal body padding, 2,2 element shadow. Slim insets: 1 px top border in `border_subtle`, 12 px top and 2 px bottom padding, 8 px horizontal padding, no outer border or shadow. `performance_deck_height(boxed, width, theme)` returns `insets + child rows height` and matches `compute_performance_deck_geometry(..., theme).height`.
- Children are three blocks packed left to right with a 20 px gap, wrapping to a new row with the same 20 px gap when they do not fit; each child is vertically centred in its row:
  - **controls**: desired width 392 px (three 120 px stacks with 16 px gaps; if content is narrower, stacks share the available width with 16 px gaps), height 30.5 px (head `line_h(Micro) = 13.5 px`, 5 px gap, 12 px bar). Pitch Bend, Mod Wheel and Expression are side by side in that order. Head: label left (`ink_muted`, 10 px mono bold uppercase), value right (`ink`, 10 px mono bold uppercase). Value text: Pitch Bend `0 %` or signed `+NN %`/`-NN %`, Mod Wheel and Expression `0..100 %`.
  - **meters**: width 206 px = 38 px label + 8 px gap + 14 segments (7 px wide, 10 px high, 2 px gap = 124 px) + 8 px gap + 28 px clip badge. Two rows of 13.5 px with a 5 px gap, height 32 px: `OUT L` then `OUT R`. The clip badge sits at the end of the `OUT L` row (height 13.5 px).
  - **master_group**: height 36 px = Master tick slider width (`196 px` target, `100 px` minimum, shrunk to `content_w - 206 - 20 - 20 - 80` when the meters and master group would otherwise not fit one row) + 20 px gap + limiter group width 80 px. Limiter group: 8 by 8 px LED, 6 px gap, then the 66 px wide LIMITER checkbox (13 px box, 7 px gap, label). Slider label is `MASTER (AUDIO OUT)` when the slider is 160 px wide or wider, otherwise `MASTER`.
- `compute_performance_deck_geometry(rect, boxed, theme)` uses `rect.x0`, `rect.y0`, `rect.w()` and returns `box = {rect.x0, rect.y0, rect.x1, rect.y0 + height}`. Callers pass a rect whose height is `performance_deck_height`.
- `ControlBayViewState` gains `PerformanceDeckState deck;`. `ControlBayView` constructors:
  - `ControlBayView(PatchEditor&, const Theme&, const FontSet&, const MeterFeed* meter = nullptr, LiveControllers* controllers = nullptr)`.
  - A null `meter` means silent (zeros); a null `controllers` uses an internal rest `LiveControllers`. `draw` keeps its existing signature. `void cancel_drag()` ends any active deck drag and releases Pitch Bend to 0.

### Deck drawing and bindings

- Boxed: `panel` fill, 1 px `border`, 2,2 `shadow_offset`; header 30 px `module_header_bg` with `module_header_text` 11 px UI semibold `PERFORMANCE DECK`, inset 12 px. Slim: no box fill, 1 px `border_subtle` top line. Registered names under `<id>` (`controlbay/deck`): `<id>`, `<id>/header`, `<id>/body`, `<id>/content`, `<id>/controls`, `<id>/pitch_bend` (`/head`, `/value`, `/bar`, `/fill`), `<id>/mod_wheel` (`/head`, `/value`, `/bar`, `/fill`), `<id>/expression` (`/head`, `/value`, `/bar`, `/fill`), `<id>/meters` (`/out_l` with `/label`, `/segs`, `/seg/0..13`; `/out_r` with `/label`, `/segs`, `/seg/0..13`), `<id>/clip`, `<id>/master_group`, `<id>/master` (TAD tick slider names `/head`, `/label`, `/track`, `/value`, `/thumb`), `<id>/limiter_group`, `<id>/limiter_led`, `<id>/limiter` (TAD checkbox `/box`).
- The three performance controls read `controllers.position(Controller::PitchBend|ModWheel|Expression)` every draw while not dragging. Drag on a bar maps pointer x linearly across the full bar rect: Pitch Bend `-1..1`, Mod Wheel and Expression `0..1`, clamped; pressing jumps to the pointer value. Each change sends `controllers.set(controller, value)`; only a changed value is sent. While dragging the control draws the sent value. On mouse release, focus loss (`io.AppFocusLost` or `!io.MouseDown[0]`) or `cancel_drag()`/`cancel_performance_deck_drag`, the drag ends: Pitch Bend calls `controllers.release(Controller::PitchBend)` (value 0), Mod Wheel and Expression keep their sent value. No Patch field or `PatchEditor` edit is touched by controller moves.
- Bars are 12 px high, 1 px `border`, `bg` fill. Fill is inside the 1 px border in `ink`: Mod Wheel and Expression from the inner left to `value * inner_w`; Pitch Bend from the inner centre toward `value * inner_w / 2` (zero width at 0). `name_rect` for `/fill` is the computed fill rectangle.
- Meters read `meter->read()` (null `meter` is silent). For each channel, `db = 20*log10(max(peak, 1e-9))`, `fraction = clamp((db + 60) / 66, 0, 1)`, `lit = lround(fraction * 14)`. Segments `0..lit-1` are lit; index 13 uses `status_error` when clipping or latched, index 12 and 13 use `status_warning` when lit; other lit segments are `ink`; unlit segments are `border_subtle`. Both channels use their own peak; no artificial offset for the right channel. Each segment rectangle is named.
- Limiter on means `editor.patch().settings.safety_limiter`. Clip threshold is +0.5 dBFS on either channel peak (`linear > 10^(0.5/20)`). `clipping = above_threshold && !limiter_on`. Drawing sets `state.clipped = true` while `clipping`; clicking `<id>/clip` clears `state.clipped` before that frame's latch test (so it stays cleared only when the current peak is not clipping). The clip badge draws `CLIP` in `status_error` 10 px mono bold when latched. The LED is `status_warning` fill and border when `limiter_on && above_threshold`, otherwise `bg` fill and `border` outline.
- Master binds the first `audio_out` Module in Patch order (`info_of(id)->type == "audio_out"`): value is its `gain` Parameter, disabled when no `audio_out` exists. TAD `draw_tick_slider` is used with label `MASTER (AUDIO OUT)`/`MASTER`, `ValueSpec` min -60, max 6, default 0, `Decibels`, display unit `dB`, Linear, centred, 11 ticks, accent thumb; changes call `editor.set_param(id, "gain", round(value, 4))`. With no `audio_out` the slider is disabled and draws the rest 0 dB value; no edit occurs.
- LIMITER checkbox uses TAD `draw_checkbox`; a change calls `PatchEditor::set_safety_limiter(on)`. Master and limiter are excluded from ImGui default focus until keyboard navigation is visible, so an empty Patch does not draw a focus ring around LIMITER at rest; once keyboard navigation is used they stay focusable.
- `PatchEditor::set_safety_limiter(bool on)` sets `settings.safety_limiter`, increments `edit_revision()`, notifies `Edit{Edit::Structure, 0, {}, on ? 1.0 : 0.0}` and returns true. It never uses `replace_patch` or `replace_patch_silently`.

## Switch-over

`shell/gui/plugin_gui.cpp` under `PMO_UI_V14_CHROME` owns a `ui::ControlBayView` constructed with `tad_theme`, `tad_fonts`, `meter_feed` and `controllers`. When the v14 chrome bay is Control it draws `ControlBayView` in the chrome stage rect with the chrome Inspector state; the Patch Bay branch and the old non-v14 plugin window path keep the old `ControlBay` instance compiled and usable. `PluginGui::tick` requests a redraw when any of the three controller positions changes (and not otherwise, so idle redraw stays 0). `PUGL_CLOSE`, `PluginGui::hide()` and shutdown call `cancel_drag()` so a Pitch Bend drag closed mid-gesture returns to 0.
