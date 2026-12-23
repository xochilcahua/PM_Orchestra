# T4b API used by the tests

Headers: `shell/ui/patchbay/param_controls.h`, `shell/ui/patchbay/module_box.h`, `shell/ui/patchbay/patchbay.h`, `shell/ui/patchbay/patch_editor.h`.

## Parameter metadata (`param_controls.h`)

```cpp
enum class ParamWidgetKind { Knob, VerticalSlider, TickSlider, Dropdown, Switcher, Stepper };

struct MainParamSpec {
  const char* type;
  const char* param;
  ParamWidgetKind widget;
  const char* display_unit;
  bool centred;
};

std::span<const MainParamSpec> main_param_specs();
const MainParamSpec* find_main_param(std::string_view type, std::string_view param);
bool module_has_editor(std::string_view type);
const char* module_editor_title(std::string_view type);
bool module_is_voice_boundary(std::string_view type);
bool param_disabled(const PatchModule& module, const ModuleInfo& info, std::string_view param);
bool modal_table_b_present(const PatchModule& module);
ValueSpec param_value_spec(const ModuleInfo& info, std::string_view module_type, const ParamInfo& param);
std::string format_module_value(const ModuleInfo& info, std::string_view module_type, const ParamInfo& param,
                                double engine_value);
double param_engine_to_display(std::string_view module_type, std::string_view param, double engine_value);
double param_display_to_engine(std::string_view module_type, std::string_view param, double display_value);
```

`main_param_specs()` is the single reviewed table used for EXP/CMP controls. `param_value_spec` uses real `ParamInfo` ranges/defaults/choices and display units from the main table, with Wavetable `fine` mapped from its real `-1..1` Semitones value to displayed cents `-100..100`. `param_disabled` implements the keyed disabled rules for Strike `length`, Filter `gain`, Drive `crush`, LFO and Delay `rate`/`time`/`division`, and Modal `b_ratio`/`coupling`.

## Module box (`module_box.h`)

```cpp
struct CanvasSize { float width; float height; };
CanvasSize module_box_size(const PatchModule& module, const ModuleInfo& info, ModuleDensity density);
CanvasSize module_box_size_with_error(const PatchModule& module, const ModuleInfo& info, ModuleDensity density,
                                      std::string_view error);
```

The width keeps the T4a formula: `156` at Minimal, otherwise `clamp(140 + 24 * params.size(), 176, 268)`. Height comes from the real box layout (header, error bar when present, port rows, and visible main controls per density).

## View additions (`patchbay.h`)

```cpp
void set_on_open_editor(std::function<void(uint32_t)> f);
void set_module_error(uint32_t module, std::string error);
void clear_module_error(uint32_t module);
std::string_view module_error(uint32_t module) const;
```

`PatchEditor::set_density(uint32_t id, ModuleDensity density)` stores the C1 `density` field.

## Registered names

For module id `N`, prefix `patchbay/box/N`:

- box: `patchbay/box/N`
- header: `/header`, `/header/density`, `/header/icon`, `/header/title`, `/header/editor`, `/header/voice_tag`, `/header/bypass_tag`, `/header/error`, `/header/selected_dot`
- body: `/body`, `/error_bar`
- ports: `/port/inlet/<id>`, `/port/outlet/<id>`, `/port/param/<id>` (pin rects) and `/port_row/<kind>/<id>`
- controls: `/param/<param>` (TAD widget base), with TAD part names below it (`/svg`, `/label`, `/value`, `/track`, `/thumb`, `/minus`, `/val`, `/plus`, `/input`, `/seg/<i>`, `/option/<i>`, `/edit`); the box also registers `/param/<param>/row` for compact rows and `/param/<param>/value` where the widget has no readout. Clicking a compact numeric `/value` opens `/edit` starting from the shortened shown text; Enter or focus loss commits the parsed value, and unchanged or equal-parsed text commits nothing.
- tooltips: `patchbay/box/N/density_tooltip`, `patchbay/box/N/editor_tooltip`.
