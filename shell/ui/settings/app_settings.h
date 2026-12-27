// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <settings/accent_picker.h>
#include <tad/dialogs.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/theme.h>
#include <tad/value_widgets.h>

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using gui::Rect;

class NoteKeys;

enum class HostMode { Standalone, Plugin };

struct AppSettings {
  ThemeMode theme_mode = ThemeMode::Light;
  std::string accent_light = "#C93B2B";
  std::string accent_dark = "#3B6EA5";
  int ui_scale = 100;
  int layout_spacing = 50;
  bool snap_to_grid = true;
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
bool save_app_settings(const std::filesystem::path& path, const AppSettings& settings,
                       std::string* error = nullptr, std::filesystem::path* backup_path = nullptr);
AppSettingsLoad load_user_settings();
bool save_user_settings(const AppSettings& settings, std::string* error = nullptr,
                        std::filesystem::path* backup_path = nullptr);

struct AppSettingsPanelState {
  std::map<std::string, DropdownState> audio_midi_dropdowns;
  std::string audio_midi_error;
  AccentPickerState accent;
  DropdownState ui_scale;
  ValueWidgetState ui_scale_custom;
  bool ui_scale_refused = false;
  FolderDialogState folder;
  TooltipState folder_tooltip;
  bool accent_drag_changed = false;
};

struct AppSettingsCallbacks {
  std::function<void()> on_change;
  std::function<void()> on_commit;
  std::function<bool()> choose_folder;
  NoteKeys* note_keys = nullptr;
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
