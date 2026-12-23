# T10 Control Bay DADSR and LFO API

Headers: `shell/ui/controlbay/envelope.h` and `shell/ui/controlbay/lfo.h`, included as
`<controlbay/envelope.h>` and `<controlbay/lfo.h>`. The library `pmo_controlbay` gains
`target_include_directories(pmo_controlbay PRIVATE ${PROJECT_SOURCE_DIR}/modules)` so the Envelope
editor uses `pmo::envelope::curve_shape` from `modules/envelope/envelope.h` directly. Tests link
`pmo_link_modules(test_ui_T10)` and the `modules` include directory.

Both controls bind to a real Patch Module by `uint32_t module_id` through `PatchEditor`. Every edit
calls `PatchEditor::set_param`, so the Patch Parameter and `PatchEditor::on_edit` (`Edit::Parameter`)
change. Ranges, defaults, Choice options, labels and types come from `PatchEditor::param_info` /
`Registry`; only the Envelope and LFO Parameter ids are named, as fixed by the Module contracts.

## envelope.h

```cpp
namespace pmo::ui {

struct EnvelopeValues {
  double delay = 0.0, attack = 0.0, decay = 0.0, sustain = 0.0, release = 0.0;
  double attack_curve = 0.0, decay_curve = 0.0, release_curve = 0.0;
};

enum class EnvelopeCurveKind { Attack, Decay, Release };

double envelope_curve_value(EnvelopeCurveKind kind, double frac, double curve);
std::string format_envelope_time(double seconds);
double parse_envelope_time(std::string_view text);

float nice_envelope_span(double total_seconds);
float envelope_hold_time(const EnvelopeValues& values, float span);
float envelope_auto_span(const EnvelopeValues& values, float span);

struct EnvelopePoint { float x = 0.0f, y = 0.0f; };
struct EnvelopeNode { float x = 0.0f, y = 0.0f, r = 0.0f; bool zero = false; };

struct EnvelopeGeometry {
  Rect box, header, canvas, readout;
  std::array<Rect, 5> cells;
  Rect scale_readout, four_s, fit;
  float pad_left = 0.0f, pad_right = 0.0f, pad_top = 0.0f, pad_bottom = 0.0f;
  float base_y = 0.0f, peak_y = 0.0f, usable_w = 0.0f, usable_h = 0.0f;
  float hold_time = 0.0f;
  float x_delay = 0.0f, x_attack = 0.0f, x_decay = 0.0f, x_sustain = 0.0f, x_release = 0.0f;
  float y_sustain = 0.0f;
  EnvelopeNode delay_node, attack_node, decay_sustain_node, sustain_node, release_node;
  std::vector<EnvelopePoint> attack_px, decay_px, release_px;
};

EnvelopeValues read_envelope_values(const PatchEditor& editor, uint32_t module_id);
EnvelopeGeometry compute_envelope_geometry(const Rect& box, const EnvelopeValues& values, float view_span,
                                           float scale, float locked_hold = -1.0f);

struct EnvelopeControlState {
  float view_span = 4.0f;
  std::string message;
  std::function<void(std::string_view)> on_message;
  int edit_cell = -1;
  bool edit_focus = false;
  bool edit_invalid = false;
  char edit_text[64] = {};
  int hover_cell = -1;
  int drag = 0;
  int hover_node = 0;
  int hover_curve = 0;
  float drag_start_x = 0.0f, drag_start_y = 0.0f;
  float locked_span = 0.0f, locked_hold = 0.0f;
  EnvelopeValues drag_start_values;
};

bool draw_envelope(const char* id, const Rect& rect, PatchEditor& editor, uint32_t module_id,
                   EnvelopeControlState& state, const Theme& theme, const FontSet& fonts);

}
```

### Envelope maths and view mapping

- `envelope_curve_value(kind, frac, curve)` returns the Envelope Module's `curve_shape(frac, c)` with
  `c = curve` for `Attack` and `c = -curve` for `Decay` and `Release`. `frac` is clamped to 0..1.
  The production function is `pmo::envelope::curve_shape<float>` from the Module header (series for
  small arguments, exponential otherwise); no prototype power approximation is used.
- `compute_envelope_geometry` maps time with `timeToNorm(t, span) = t <= 0 ? 0 :
  pow(min(1, t / span), 0.72)` and `normToTime(u, span) = u <= 0 ? 0 : pow(u, 1 / 0.72) * span`.
  Horizontal padding is 18 and 16, vertical padding 14 and 22, times `scale`; `usable_w = max(80 *
  scale, canvas.w - pad_left - pad_right)`, `usable_h = max(24 * scale, base_y - peak_y)`.
  `base_y = canvas.y1 - pad_bottom`, `peak_y = canvas.y0 + pad_top`.
- `x_delay = tToX(delay)`, `x_attack = max(x_delay + (attack > 0 ? 4 * scale : 0), tToX(delay +
  attack))`, `x_decay = max(x_attack + (decay > 0 ? 4 * scale : 0), tToX(delay + attack + decay))`,
  `y_sustain = base_y - sustain * usable_h`, `x_sustain = min(canvas.x1 - pad_right, max(x_decay +
  12 * scale, tToX(delay + attack + decay + hold)))`, `x_release = min(canvas.x1 - pad_right,
  max(x_sustain + (release > 0 ? 4 * scale : 0), tToX(delay + attack + decay + hold + release)))`.
- `hold = locked_hold >= 0 ? locked_hold : envelope_hold_time(values, view_span)`.
  `envelope_hold_time(values, span) = max(0.22, min(span * 0.16, max(0.22, active * 0.2)))` where
  `active = delay + attack + decay + release`.
- `nice_envelope_span(total)` is the first stop in `{0.5, 1, 2, 4, 8, 12, 20, 30, 60, 120}` that is
  `>= max(0.45, total * 1.15)`, else 120. `envelope_auto_span(values, span)` returns
  `active + hold > span * 0.96 ? nice_envelope_span(active + hold) : span` using the current span
  for `hold`.
- `attack_px`, `decay_px`, `release_px` each hold 41 points (`i = 0..40`, `frac = i / 40`).
  Attack point `i`: `(x_delay + (x_attack - x_delay) * frac, base_y + (peak_y - base_y) *
  envelope_curve_value(Attack, frac, attack_curve))`. Decay point `i`: `(x_attack + (x_decay -
  x_attack) * frac, peak_y + (y_sustain - peak_y) * envelope_curve_value(Decay, frac, decay_curve))`.
  Release point `i`: `(x_sustain + (x_release - x_sustain) * frac, y_sustain + (base_y - y_sustain) *
  envelope_curve_value(Release, frac, release_curve))`. The sustain bar is the straight `accent`
  curve from `(x_decay, y_sustain)` to `(x_sustain, y_sustain)` with the same 2 px stroke (2.8
  hovered or dragged); it is curve hit id 4 and drag kind 9, and dragging it moves decay
  horizontally and sustain vertically with the decay/sustain-node formula and Shift fine 0.25.
- Nodes: `delay_node{x_delay, base_y, delay > 0 ? 4.3 : 3.4, delay <= 0}`, `attack_node{x_attack,
  peak_y, 4.3, false}`, `decay_sustain_node{x_decay, y_sustain, 4.3, false}`, `sustain_node{x_sustain,
  y_sustain, 4.3, false}`, `release_node{x_release, base_y, 4.3, false}`; radii multiply by `scale`.
- Geometry rectangles at `scale`: outer box `rect`; border is `1 * scale`; `header` is the inset top
  strip of height `30 * scale`; `readout` is the inset bottom strip of height `1 * scale + (line_h(10
  * scale) + 10 * scale)`, where `line_h(v) = v * 1.35`; `canvas` is the inset between header and
  readout; cells are `readout.w / 5` wide (last cell ends at `readout.x1`). Header tools are right
  aligned with `12 * scale` inset: `fit`, then `10 * scale` gap, `four_s`, then `10 * scale` gap,
  `scale_readout`; tool text is 10 px mono bold (`scale_readout` mono regular) with line height
  `1.35 * 10 * scale`, buttons add `3 * scale` horizontal and `2 * scale` vertical padding, and the
  three tool boxes are vertically centred in the header. Title inset is `12 * scale`.

### Envelope behaviour

- `draw_envelope` returns false and registers nothing when `module_id` is missing or its
  Registry type is not `envelope`; it returns true when it draws. Otherwise it draws a `panel` box with `border` 1 px and a 2,2
  `shadow_offset` element shadow. The header is `module_header_bg` with `module_header_text`,
  title `ENVELOPE (DADSR)` in 11 px UI semibold uppercase. Scale readout shows
  `format_envelope_time(view_span)` uppercased at 75% opacity; `4S` and `FIT` are focusable buttons
  at 75% opacity (100% and underline on hover); click, Enter or Space on `4S` sets `view_span = 4`,
  on `FIT` sets `view_span = max(0.5, nice_envelope_span(active + max(0.25, active * 0.2)))`.
  The draw applies `envelope_auto_span` when not dragging and stores the result in `state.view_span`.
- Canvas click/drag (one focusable canvas button): nodes are tested first in reverse DOM order
  (release, sustain, decay_sustain, attack, delay) with hit radius `12 * scale`; then curve hit
  thresholds of `9 * scale` from the polylines in reverse order (release, sustain bar, decay,
  attack). Node drag:
  `target = normToTime(max(0, start_node_u + dx * fine / usable_w), locked_span)` with `fine = shift
  ? 0.25 : 1`, `start_node_u = (node.x - canvas.x0 - pad_left) / usable_w`, locked span/hold captured
  at press. delay = clamp(target, min, max); attack = clamp(target - start.delay); decay and
  sustain node sets decay = clamp(target - start.delay - start.attack) and sustain = clamp(start
  .sustain - dy * fine / usable_h); sustain node sets only sustain the same way; release =
  clamp(target - start.delay - start.attack - start.decay - locked_hold). Time results round to 3
  decimals, sustain rounds to 3 decimals, clamps use the real ParamInfo min/max. Curve drag:
  `value = round2(clamp(start + dy * (shift ? 0.3 : 1) * sign / 65, -1, 1))`, signs `+1` attack,
  `-1` decay, `-1` release; curve drags use delta from press. Press begins a drag only when the hit
  test succeeds. Changes apply through `PatchEditor::set_param`.
- Wheel over canvas: `view_span = clamp(round3(view_span * exp(clamp(dy, -40, 40) * 0.0045)), 0.25,
  120)`, then the auto-span rule applies.
- Readout cells show `format_envelope_time` values for delay/attack/decay/release and
  `round(sustain * 100) + "%"` for sustain, labels `DLY`, `A`, `D`, `S`, `R`. Hover uses
  `surface_elevated` background and `accent` key. Click or Enter starts editing; the input takes
  `format_envelope_time`-independent raw number: times initialize with the value rounded to 3
  decimals without trailing zeroes, sustain initializes as an integer percent. Enter or blur
  commits, Escape cancels. Time parsing follows `parse_envelope_time`: optional decimal positive
  number with optional whitespace and `ms`, `s` or `sec` suffix (case-insensitive), otherwise NaN;
  valid range is the Parameter's real min/max (0 to 30 s). A valid commit sets the Parameter
  (times rounded to 4 decimals, sustain = percent / 100); an invalid time closes the editor and
  sets `state.message` and calls `state.on_message` with `ENVELOPE TIME MUST BE 0 S TO 30 S` without
  changing the Parameter; an invalid sustain closes without a message. Hover or focus plus
  Backspace/Delete resets the cell to its real ParamInfo default through `set_param`.
- `format_envelope_time`: 0 -> `0ms`; below 1 s -> rounded milliseconds + `ms`; otherwise 1 decimal
  `s` at 10 s or more, else 2 decimals + `s`.
- Draw order: fill shadow, box, border; header; canvas grid (base `ink_muted`, 0.5 `border_subtle`
  dashed 3/4, 1 `border_subtle`), axis labels `ink_muted` at 85% opacity (0, 0.125, 0.25, 0.5, 1.0
  times span; first `0s`, last end-anchored, prefixed with `format_envelope_time` lower case),
  delay dashed `accent` marker, accent fill at 6.5% opacity, curves `accent` stroke 2 px (2.8 hovered
  or dragged), nodes (`panel` fill, `accent` stroke 1.85; zero `ink_muted` 1.4; hover/drag stroke
  2.1 and visible `accent` core; dragging fill `accent`), readout strip and cells.
- Registered names: `<id>` (box), `<id>/header`, `<id>/scale`, `<id>/4s`, `<id>/fit`,
  `<id>/canvas`, `<id>/readout`, `<id>/cell/0..4` (delay, attack, decay, sustain, release),
  `<id>/node/delay`, `<id>/node/attack`, `<id>/node/decay_sustain`, `<id>/node/sustain`,
  `<id>/node/release` (dot bounding boxes, centre is the node), and `<id>/edit` while editing.

## lfo.h

```cpp
namespace pmo::ui {

struct LfoValues { double shape = 0.0, rate = 1.0, sync = 0.0, division = 10.0; };

struct LfoGeometry {
  Rect box, header, body, row, division_label, division, shape, switcher;
};

LfoGeometry compute_lfo_geometry(const Rect& box, float scale, float knob_size, bool tempo, float division_label_h);

LfoValues read_lfo_values(const PatchEditor& editor, uint32_t module_id);

struct LfoControlState {
  ValueWidgetState rate;
  DropdownState shape;
  DropdownState division;
};

bool draw_lfo(const char* id, const Rect& rect, PatchEditor& editor, uint32_t module_id,
              LfoControlState& state, const Theme& theme, const FontSet& fonts, const Rect& viewport,
              float knob_size = 46.0f);

}
```

### LFO geometry and behaviour

- `draw_lfo` returns false and registers nothing when `module_id` is missing or its Registry type is
  not `lfo`; it returns true when it draws. Header is `30 * scale` high inside the 1 px border, `module_header_bg` /
  `module_header_text`, 11 px UI semibold uppercase text = `PatchModule::label` when present else
  the Module label, inset `12 * scale`. Body is the inset remainder, padding `12 * scale` vertical
  and `14 * scale` horizontal, with 10 * scale gaps between the row, Shape dropdown and switcher.
  `row` occupies the remaining height after the two 24 * scale controls and the two 10 * scale gaps
  (`row = content x0..x1, content y0 .. content y0 + content_h - 48 * scale - 20 * scale`). Shape is
  the 24 * scale bottom control above the 24 * scale Free/Tempo switcher; both span the body content
  width. `tempo` selects Division in the row: a `DIVISION` label (`ink_muted`, 11 px mono bold,
  line height `14.85 * scale`) plus a 4 * scale bottom margin and a 24 * scale full-width dropdown,
  the whole block vertically centred in `row`; otherwise the RATE knob (`knob_size` logical,
  `ValueSpec` from real ParamInfo: min 0.01, max 100, def 1, Fine, Hz) is centred both ways in
  `row`; its wrap rect is `max(knob_size * scale, label width "RATE", readout width max(44 * scale,
  text "1.00 HZ"))` by `knob_size * scale + 6 * scale + 2 * line_h(10 * scale)`.
- Rate knob is T2a `draw_knob` with label `RATE`, name `<id>/rate`; Shift fine, double-click or
  hover Backspace/Delete reset to the real default, typed readout valid/invalid all come from T2a.
  On change, `rate = round3(value)` is written with `set_param`.
- Shape dropdown is T2b `draw_dropdown`, name `<id>/shape`, options from the real `shape` Choice
  ParamInfo (6 labels), icons mapped from each label lower-cased with non-alphanumeric runs replaced
  by `-` (the IconAtlas LFO category), icon category `IconCategory::Lfo`. Selecting option `i`
  writes Choice index `i` to `shape`. Division dropdown is name `<id>/division`, real 20 Choice
  labels, no icons; selecting option `i` writes Choice index `i` to `division`.
- Free/Tempo is T2b `draw_switcher`, name `<id>/switcher`, options `Free` and `Tempo`, compact
  height 24 * scale, 100% width; selecting segment `i` writes Choice index `i` to `sync`. It
  determines whether Rate or Division is shown.
- Registered names: `<id>`, `<id>/header`, `<id>/body`, `<id>/row`, `<id>/shape`,
  `<id>/switcher` with `<id>/switcher/seg/0..1`, plus either `<id>/rate` (with T2a sub-names
  `/svg`, `/label`, `/readout`, `/edit`, or `/value` etc.) or `<id>/division_label` and
  `<id>/division`. Dropdown popup names come from T2b (`<id>/shape/popup`, `/option/i`, ...).
- Colours, fonts, shadows, strokes and icons come only from `Theme`, `FontSet`, `kTokens` and
  `IconAtlas`; box is `panel` with `border` and element shadow, header is `module_header_bg` /
  `module_header_text`, dropdowns/switcher are T2b.

## Evidence and tests

`tests/ui/T10/fixtures/controls.json` is generated by `tests/ui/T10/make_fixtures.py` from real
Envelope/LFO Patch JSON. Tests in `tests/ui/T10` cover curve samples against the rendered Envelope
Module output, geometry/nodes/readout rects, all gestures and typed ranges, real Parameter binding
and edit callbacks, LFO choices via real indices, light/dark token pixels, idle draw hash unchanged
over 30 ticks, and reviewed goldens at 800x500 and 1344x756 in light at 1x/2x plus one dark
800x500 1x sample. Evidence lives in `evidence/ui-v14/T10/`.
