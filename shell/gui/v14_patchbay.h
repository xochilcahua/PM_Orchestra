// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrome/app.h>
#include <curve_edit/curve_edit_editor.h>
#include <editors/curve_editor.h>
#include <expression/expression_editor.h>
#include <inspector/inspector.h>
#include <inspector/layout_spacing.h>
#include <library/preset_bay.h>
#include <modetable/mode_table_editor.h>
#include <patchbay/commands.h>
#include <patchbay/history.h>
#include <patchbay/history_bindings.h>
#include <patchbay/patchbay.h>
#include <patchbay/shortcuts.h>
#include <file_request.h>
#include <pmo/gui/ui.h>
#include <segments/segments_editor.h>
#include <sequencer/sequencer_editor.h>
#include <settings/app_settings.h>
#include <settings/patch_settings.h>
#include <tad/font.h>
#include <tad/theme.h>
#include <wavetable/wavetable_picker.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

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
  void leave();
  void attach_controlbay(ui::ControlBayView& view);
  void pinch(float x, float y, float factor);
  void set_file_panel(ui::FilePanel panel);
  void take_file_answers();
  void set_on_settings_changed(std::function<void()> callback) { on_settings_changed_ = std::move(callback); }

  ui::PatchHistory& history() { return history_; }
  ui::PatchBay& bay() { return bay_; }
  ui::PatchCommands& commands() { return commands_; }
  ui::InspectorPanel& inspector() { return inspector_; }
  ui::PresetBay& presets() { return presets_; }
  ui::AppSettings& settings() { return app_settings_; }
  void draw_editors();

 private:
  void open_editor_for(uint32_t module);
  bool editor_open() const;
  void close_editors();
  void save_settings();
  void keep_layout_spacing();
  void release_on_exit_paths();
  bool choose_patch_folder();
  bool canvas_blocked() const;

  ui::PatchEditor& editor_;
  std::shared_ptr<V14PatchBay*> alive_ = std::make_shared<V14PatchBay*>(this);
  ui::FilePanel file_panel_;
  std::vector<std::function<void()>> file_answers_;
  ui::Rect stage_{};
  ui::Theme& theme_;
  const ui::FontSet& fonts_;
  ui::PatchHistory history_;
  ui::PatchBay bay_;
  ui::PatchCommands commands_;
  ui::LayoutSpacing layout_spacing_;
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
  bool was_dragging_ = false;
  bool question_was_open_ = false;
  int editors_drawn_frame_ = -1;
  int last_bay_ = 0;
  bool last_inspector_ = false;
  bool last_add_modal_ = false;
  bool last_context_menu_ = false;
  bool last_alert_ = false;
  bool last_editor_ = false;
  bool last_popup_ = false;
  uint64_t last_load_generation_ = 0;
  uint64_t last_other_patches_ = 0;
  ui::PatchShortcutContext shortcut_context_;
  ui::ModeTableEditor& modetable_;
  ui::WavetablePicker& wavetable_;
  ui::CurveEditor curves_;
  ui::CurveEditEditor curve_edit_;
  ui::SequencerEditor sequencer_;
  ui::SegmentsEditor segments_;
  ui::ExpressionEditor expression_;
  ui::chrome::App& app_;
  ui::PresetBay presets_;
};

}
