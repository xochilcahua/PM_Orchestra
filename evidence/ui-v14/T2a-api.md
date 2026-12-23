# T2a value widgets API

Headers: `shell/ui/tad/format.h`, `shell/ui/tad/value_widgets.h`.

## `format.h`

`namespace pmo::ui`

```cpp
enum class Taper { Linear, Fine };

struct ValueSpec {
  double min = 0.0;
  double max = 1.0;
  double default_value = 0.0;
  std::string id;
  std::string unit;
  std::string display_unit;
  std::string type = "float";
  Taper taper = Taper::Linear;
  bool centred = false;
  std::vector<std::string> choices;
};

double semitones_to_hz(double semitones);
double hz_to_semitones(double hz);
std::string format_hz(double hz);
std::string format_sec(double sec);
std::string format_spec_value(double value, const ValueSpec& spec);
double parse_user_typed_value(std::string_view raw, const ValueSpec& spec);
double val_to_norm(double val, double min, double max, Taper taper, bool centred);
double norm_to_val(double norm, double min, double max, Taper taper, bool centred);
```

`hz_to_semitones` clamps its input to 0.5 Hz or higher, as the prototype does. `format_spec_value` follows `formatSpecValue` in `app/widgets.js` (including its unit strings).
`parse_user_typed_value` returns NaN for text it cannot parse.

## `value_widgets.h`

`namespace pmo::ui`

```cpp
struct ValueUi {
  const Theme& theme;
  const FontSet& fonts;
};

struct ValueWidgetState {
  bool editing = false;
  bool focus_edit = false;
  bool invalid = false;
  float invalid_seconds = 0.0f;
  char edit_text[64] = {};
  bool dragging = false;
  bool drag_moved = false;
  bool drag_before = false;
  float drag_start_x = 0.0f;
  float drag_start_y = 0.0f;
  double drag_last_norm = 0.0;
  double drag_start_norm = 0.0;
  double last_click_time = -1.0e9;
  float last_click_x = 0.0f;
  float last_click_y = 0.0f;
  bool last_click_valid = false;
  bool pending_reset = false;
  bool refocus = false;
};

struct ValueWidgetOptions {
  std::string label;
  float size = 0.0f;
  float height = 0.0f;
  float width = 200.0f;
  int ticks = 11;
  float step = 0.0f;
  bool disabled = false;
  bool modulated = false;
  bool exposed = false;
  bool selected = false;
  bool accent_thumb = false;
  std::string name;
  std::function<void()> on_before_change;
  std::function<void(double)> on_change;
  std::function<void(double)> on_commit;
  std::function<void()> on_select;
};

struct ValueWidgetResult {
  bool changed = false;
  bool committed = false;
  bool reset = false;
  bool before_change = false;
  bool editing = false;
  bool invalid = false;
  bool focused = false;
  bool hovered = false;
  bool dragging = false;
  double value = 0.0;
};

ValueWidgetResult draw_knob(const ValueUi& ui, const char* id, const ValueSpec& spec, double& value,
                            const ValueWidgetOptions& options, ValueWidgetState& state);
ValueWidgetResult draw_vslider(const ValueUi& ui, const char* id, const ValueSpec& spec, double& value,
                               const ValueWidgetOptions& options, ValueWidgetState& state);
ValueWidgetResult draw_tick_slider(const ValueUi& ui, const char* id, const ValueSpec& spec, double& value,
                                   const ValueWidgetOptions& options, ValueWidgetState& state);
```

Each widget draws at the current ImGui cursor position, advances the cursor past its whole box,
and registers named rectangles under `options.name` (or `id` when `name` is empty):

- base name: whole widget box
- `/svg`, `/label`, `/readout`: knob graphic, label and readout
- `/svg`, `/label`, `/thumb`: vertical fader graphic, label and thumb
- `/head`, `/label`, `/value`, `/track`, `/thumb`: tick slider parts
- `/badge/modulated`, `/badge/exposed`: state badges when present
- `/edit`: inline numeric entry while editing

Interactions:

- Knob drag changes 140 logical px per full range, Shift 700 px per full range.
- Fader and tick slider drag follow the pointer; Shift scales pointer movement to one fifth.
- Double-click resets to `spec.default_value`; Backspace or Delete resets the hovered or
  focused widget. A double-click is two clicks without a drag between them.
- Right/Up and Left/Down arrows move 1 % of normalised travel, Shift 0.1 %; Home and End
  jump to the range ends; typed integer specs move by one; a positive `options.step` snaps.
  A focused widget consumes those navigation keys so ImGui focus stays on it.
- Enter or clicking the readout or value opens inline numeric entry; Enter or blur applies,
  Escape cancels and an unparsable or out-of-range value shows the error style for 450 ms and
  then closes without changing the value. Enter and Escape return keyboard focus to the widget.
- Disabled widgets ignore all input.
- A focused widget draws a 2 px accent ring 1 px outside its box.
