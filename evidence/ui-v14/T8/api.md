# T8 settings API

Headers live under `shell/ui/settings/` and include with `<settings/...>`.

## `patch_settings.h`

```cpp
namespace pmo::ui {
using gui::Rect;

struct PatchSettingsPanelState {
  StepperState polyphony;
  DropdownState block_size;
  ValueWidgetState glide;
  struct SeedState {
    bool editing = false;
    bool invalid = false;
    std::string buffer;
    bool request_focus = false;
  } seed;
  bool restart_warning = false;
};

struct PatchSettingsCallbacks {
  std::function<void()> on_before_change;
  std::function<void()> on_change;
  std::function<void()> on_commit;
};

struct PatchSettingsPanelResult {
  bool changed = false;
  float height = 0.0f;
};

PatchSettingsPanelResult draw_patch_settings(const char* id, const Rect& rect, const Rect& viewport,
                                             PatchSettings& settings, PatchSettingsPanelState& state,
                                             const Theme& theme, const FontSet& fonts,
                                             const PatchSettingsCallbacks& callbacks = {});
}
```

`draw_patch_settings` draws the PATCH SETTINGS panel into `rect` from its top-left; `viewport` is used for the Block Size dropdown popup. It returns the required content height and whether this frame changed a field. It binds the real `pmo::PatchSettings` fields: `polyphony`, `mono`, `legato`, `glide_time` (seconds, 0 to 30), `note_priority`, `rate_class`, `block_size`, `seed` (uint64), `safety_limiter`. `restart_warning` becomes true only after changing Polyphony, Sample Rate or Block Size. `legato` and `note_priority` are disabled unless Mono. `on_before_change` fires before a field is written, `on_change` after, `on_commit` after a slider drag or reset.

Names registered under `<id>`: `heading/voices`, `heading/engine`, `row/<field>`, `label/<field>`, `polyphony` (+ `/minus`, `/val`, `/plus`, `/input`), `mono` (+ `/seg/0..1`), `legato` (+ `/box`), `priority` (+ `/seg/0..2`), `glide` (+ `/head`, `/label`, `/value`, `/track`, `/thumb`, `/edit`), `rate` (+ `/seg/0..2`), `block` (+ `/popup`, `/option/N`), `seed` (+ `/minus`, `/val`, `/plus`, `/input`), `limiter` (+ `/box`), `warning` (+ `/icon`, `/text`). TAD's `draw_stepper` takes `int*`; Seed supports the real uint64 field with the same box layout and named parts.

## `accent_picker.h`

```cpp
namespace pmo::ui {
using gui::Rect;

const std::vector<std::string>& accent_swatches();

struct AccentPickerState {
  bool open = false;
  ColorPickerState picker;
  Rect trigger_rect{};
};

struct AccentPickerResult {
  bool changed = false;
  bool open = false;
  std::string hex;
};

void open_accent_picker(AccentPickerState& state, std::string_view current_hex);
void close_accent_picker(AccentPickerState& state);
bool draw_accent_trigger(const char* id, const Rect& rect, AccentPickerState& state, std::string_view current_hex,
                         const Theme& theme, const FontSet& fonts);
AccentPickerResult draw_accent_popover(const char* id, AccentPickerState& state, std::string_view current_hex,
                                       const Theme& theme, const FontSet& fonts, const Rect& viewport);
}
```

`draw_accent_trigger` draws the swatch + hex button and toggles `state.open`; it returns whether the trigger was pressed. `draw_accent_popover` draws the T2b `draw_color_picker` popover anchored below the trigger (right aligned, clamped to `viewport`) when open, closes on Escape or outside click, and returns the normalized hex and whether it changed. Swatches are the 12 drafting accents in prototype order.

## `app_settings.h`

```cpp
namespace pmo::ui {
enum class HostMode { Standalone, Plugin };

struct AppSettings {
  ThemeMode theme_mode = ThemeMode::Light;
  std::string accent_light = "#C93B2B";
  std::string accent_dark = "#3B6EA5";
  int ui_scale = 100;
  std::string storage_path = "~/Documents/PM Orchestra";
  std::string accent() const;
  void set_accent(std::string_view hex);
};

struct AudioMidiOption {
  std::string id;
  std::string label;
};

enum class AudioMidiRowKind { Devices = 0, Channels = 1, Rates = 2, BufferSizes = 3, MidiInputs = 4 };

struct AudioMidiRow {
  std::string key;
  AudioMidiRowKind kind = AudioMidiRowKind::Devices;
  std::string label;
  std::vector<AudioMidiOption> options;
  std::string selected;
};

class AudioMidiHost {
 public:
  virtual ~AudioMidiHost() = default;
  virtual std::vector<AudioMidiRow> rows() const = 0;
  virtual bool select(const AudioMidiRow& row, const AudioMidiOption& option, std::string& error) = 0;
  virtual std::string error() const = 0;
};

std::string app_version_string();
void apply_app_settings(const AppSettings& settings, Theme& theme);
std::filesystem::path user_settings_path();

struct AppSettingsLoad {
  AppSettings settings;
  bool loaded = false;
  bool damaged = false;
  std::string error;
};

AppSettingsLoad load_app_settings(const std::filesystem::path& path);
bool save_app_settings(const std::filesystem::path& path, const AppSettings& settings, std::string* error = nullptr);
AppSettingsLoad load_user_settings();
bool save_user_settings(const AppSettings& settings, std::string* error = nullptr);

struct AppSettingsPanelState {
  std::map<std::string, DropdownState> audio_midi_dropdowns;
  std::string audio_midi_error;
  AccentPickerState accent;
  ValueWidgetState ui_scale;
  FolderDialogState folder;
  TooltipState folder_tooltip;
};

struct AppSettingsCallbacks {
  std::function<void()> on_change;
};

struct AppSettingsPanelResult {
  bool changed = false;
  float height = 0.0f;
};

AppSettingsPanelResult draw_app_settings(const char* id, const Rect& rect, const Rect& viewport, HostMode host,
                                         AppSettings& settings, AudioMidiHost* audio_midi,
                                         AppSettingsPanelState& state, Theme& theme, const FontSet& fonts,
                                         const AppSettingsCallbacks& callbacks = {});
}
```

Persistence is per user, never in a Patch, and stores only settings that exist without a host: `format`, `theme_mode`, `accent_light`, `accent_dark`, `ui_scale`, `storage_path`. `user_settings_path()` is `$HOME/Library/Application Support/PM Orchestra/settings.json` on macOS, `%APPDATA%/PM Orchestra/settings.json` on Windows, and `$XDG_CONFIG_HOME/pmo-orchestra/settings.json` (or `~/.config/pmo-orchestra/settings.json`) on Linux. `save_app_settings` creates parent directories and writes atomically through a temporary file, overwriting an existing file. `load_app_settings` returns defaults when the file is missing (`loaded=false`, `damaged=false`); any malformed, truncated, wrong-typed or out-of-range file returns defaults with `loaded=false`, `damaged=true` and an error. Unknown keys (including any old audio/MIDI keys) are ignored on load and never written back.

`AudioMidiHost` owns the real device, channel, rate, buffer-size and MIDI-input lists and current choices; the UI contains no device/channel/rate/buffer/MIDI names or option lists. A host returns ordered `AudioMidiRow`s of kinds `Devices`, `Channels`, `Rates`, `BufferSizes`, `MidiInputs`; `select` applies a choice and returns an error message, and `error` reports a host status/error string. The panel draws exactly the rows and options supplied, calls `select` on a choice, and displays the host error in an error note; if `audio_midi` is null (or in Plugin mode) the whole Audio & MIDI group, including its heading, is hidden. MIDI Out is not shown.

`draw_app_settings` takes the host-determined `HostMode` (no runtime switch). MPE is read-only `AUTO` in both modes; version is read-only. Mode, accent trigger/popover and UI scale 75–200 apply to the `Theme` at the end of the changing frame; storage path changes through the folder dialog. `on_change` fires once per frame in which an `AppSettings` field changed (host row selections are the host's own state).

Names under `<id>`: `heading/host`, `heading/audio` (only when a host supplies rows or an error), `heading/interface`, `heading/system`, `row/<host key>`, `label/<host key>`, `<host key>` plus `/popup` and `/option/N`, `audio_error` (+ `/icon`, `/text`), `row/host`, `host_mode`, `host_note` (+ `/icon`, `/text`), `row/mode`, `mode` (+ `/seg/0..1`), `row/accent`, `accent` (+ `/swatch`, `/hex`, and when open `/picker` with `/sv`, `/hue`, `/hex`, `/swatch/N`), `row/ui_scale`, `ui_scale` (+ `/head`, `/label`, `/value`, `/track`, `/thumb`, `/edit`), `row/mpe`, `mpe`, `row/path`, `path`, `folder_button`, `folder_tooltip`, `folder_dialog` (+ `/path`, `/quick/0..2`, `/cancel`, `/confirm`), `row/version`, `version`.

## `shell/standalone_audio_midi_host.h`

```cpp
namespace pmo::ui {
std::unique_ptr<AudioMidiHost> make_standalone_audio_midi_host(const clap_host* host);
}
```

Implemented against clap-wrapper's existing `clapwrapper/standalone_features.h` extension (`clap-wrapper.standalone-features.draft/6`) without patching vendored code. It lists audio APIs, input/output endpoints, per-endpoint channel names, sample rates, buffer sizes and MIDI inputs from the standalone, reports `get_audio_status().last_error`, requests audio changes with `request_audio_config` and MIDI input bindings with `request_midi_bindings`. `Shell` constructs it when the plugin is created; a non-standalone host has no extension and gets nullptr, so the panel hides the group.
