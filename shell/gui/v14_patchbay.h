// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrome/app.h>
#include <inspector/inspector.h>
#include <modetable/mode_table_editor.h>
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/history_bindings.h>
#include <patchbay/patchbay.h>
#include <patchbay/shortcuts.h>
#include <pmo/gui/ui.h>
#include <settings/app_settings.h>
#include <settings/patch_settings.h>
#include <tad/font.h>
#include <tad/theme.h>
#include <wavetable/wavetable_picker.h>

#include <cstddef>
#include <cstdint>

namespace pmo::ui {
class ControlBayView;
}

namespace pmo::gui {

class V14PatchBay {
 public:
  V14PatchBay(ui::PatchEditor& editor, ui::Theme& theme, const ui::FontSet& fonts,
              ui::ModeTableEditor& modetable, ui::WavetablePicker& wavetable, ui::chrome::App& app,
              ui::HostMode host_mode = ui::HostMode::Plugin, ui::AudioMidiHost* audio_midi = nullptr,
              std::size_t history_limit = 60);

  void draw(const ui::Rect& stage, const ui::Rect& viewport);
  void handle_shortcuts();
  void attach_controlbay(ui::ControlBayView& view);
  void set_on_settings_changed(std::function<void()> callback) { on_settings_changed_ = std::move(callback); }

  ui::PatchHistory& history() { return history_; }
  ui::PatchBay& bay() { return bay_; }
  ui::PatchCommands& commands() { return commands_; }
  ui::InspectorPanel& inspector() { return inspector_; }

 private:
  void open_editor_for(uint32_t module);
  void save_settings();
  void release_on_exit_paths();

  ui::PatchEditor& editor_;
  ui::Theme& theme_;
  const ui::FontSet& fonts_;
  ui::PatchHistory history_;
  ui::PatchBay bay_;
  ui::PatchCommands commands_;
  ui::InspectorPanel inspector_;
  ui::PatchSettingsPanelState settings_state_;
  ui::PatchSettingsBinding settings_binding_;
  ui::AppSettings app_settings_;
  ui::AppSettings saved_settings_;
  ui::AppSettingsPanelState app_settings_state_;
  ui::HostMode host_mode_ = ui::HostMode::Plugin;
  ui::AudioMidiHost* audio_midi_ = nullptr;
  ui::ControlBayView* control_bay_ = nullptr;
  std::function<void()> on_settings_changed_;
  bool focus_bay_requested_ = false;
  bool path_snapshot_ready_ = false;
  int last_bay_ = 0;
  bool last_inspector_ = false;
  bool last_add_modal_ = false;
  bool last_context_menu_ = false;
  bool last_alert_ = false;
  bool last_editor_ = false;
  uint64_t last_load_generation_ = 0;
  ui::PatchShortcutContext shortcut_context_;
  ui::ModeTableEditor& modetable_;
  ui::WavetablePicker& wavetable_;
  ui::chrome::App& app_;
};

}
