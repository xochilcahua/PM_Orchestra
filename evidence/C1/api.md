# Ticket C1: the API the tests need

Tests: `tests/patch/test_patch_fields.cpp` (ctest `patch_fields`), plus the existing `patch_json` and `patch_json_edge` suites.

## `<pmo/patch.h>`

```cpp
namespace pmo {

enum class ModuleDensity : uint8_t { Expanded, Compact, Minimal };
enum class ControlWidget : uint8_t { Knob, VerticalSlider, TickSlider, Dropdown, Switcher };
enum class ControlCurve : uint8_t { Linear, Log, Exp };

struct PatchModule {
  uint32_t id = 0;
  std::string type;
  std::optional<std::string> label;
  std::optional<bool> bypass;
  std::optional<ModuleDensity> density;
  std::optional<std::string> density_raw;
  std::map<std::string, double> params;
  std::optional<Json> data;
  std::array<double, 2> pos{};
  Json unknown_params = Json::object();
  Json unknown = Json::object();
};

struct ExposedControl {
  uint32_t module = 0;
  std::string param, label;
  int slot = 0;
  std::optional<std::string> group;
  std::optional<ControlWidget> widget;
  std::optional<std::string> widget_raw;
  std::optional<ControlCurve> curve;
  std::optional<std::string> curve_raw;
  std::optional<bool> visible;
  Json unknown = Json::object();
};

struct Patch {
  PatchSettings settings;
  std::vector<PatchModule> modules;
  std::vector<PatchCable> cables;
  std::vector<ExposedControl> exposed;
  std::optional<std::string> name;
  std::optional<std::string> author;
  std::optional<std::vector<std::string>> tags;
  std::optional<std::string> notes;
  Json unknown = Json::object();
};

}
```

The new fields are optional saved fields: absent in JSON means the `std::optional` is empty, and present in JSON sets it, even when the value equals the documented default. `save_patch` writes a field only when its `std::optional` has a value. Old Patches without the fields therefore save to the same canonical document as before.

## JSON fields, types and defaults

| Location | Key | JSON type | Values | Default when absent |
|---|---|---|---|---|
| Patch | `name` | string | any | `""` |
| Patch | `author` | string | any | `""` |
| Patch | `tags` | array of strings | any order, duplicates allowed | `[]` |
| Patch | `notes` | string | any | `""` |
| Module | `label` | string | any | its `ModuleInfo::label` |
| Module | `bypass` | boolean | `true` / `false` | `false` |
| Module | `density` | string | `exp`, `cmp`, `min` | `exp` (`Expanded`) |
| Exposed Control | `group` | string | any | the Module's effective label: its saved `label`, else its `ModuleInfo::label` |
| Exposed Control | `widget` | string | `knob`, `vslider`, `tick`, `dropdown`, `switcher` | `dropdown` for a Choice Parameter, else `knob` |
| Exposed Control | `curve` | string | `LINEAR`, `LOG`, `EXP` | `LINEAR` (`Linear`) |
| Exposed Control | `visible` | boolean | `true` / `false` | `true` |

An unknown string value for `density`, `widget` or `curve` loads with the enum member empty, the default applying, and the original text in the matching `density_raw`, `widget_raw` or `curve_raw` member. Saving writes the raw text when the enum is empty; setting the enum makes saving write its canonical text. Wrong JSON types for `density`, `widget`, `curve`, `label`, `bypass`, `group` or `visible` make `load_patch` fail with an error naming the field and leave the `Patch` unchanged. A `name`, `author`, `tags` or `notes` value that is not a string, a string array or an array of strings is kept as unknown data under its original key with the field empty.

## Canonical key order

- Patch: `format`, `name`, `author`, `tags`, `notes`, `settings`, `modules`, `cables`, `exposed`, then unknown keys.
- Module: `id`, `type`, `label`, `bypass`, `density`, `params`, `data`, `pos`, then unknown keys.
- Exposed Control: `module`, `param`, `label`, `slot`, `group`, `widget`, `curve`, `visible`, then unknown keys.

Optional keys are omitted when absent. Unknown keys at every level remain preserved. `load_patch` and `save_patch` stay main-thread only; the new fields add no audio-thread work or allocation.
