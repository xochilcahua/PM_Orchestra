// SPDX-License-Identifier: GPL-3.0-or-later
#include "v14_patchbay.h"

#include <controlbay/controlbay.h>
#include <inspector/bypass.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/registry.h>

#include <functional>
#include <string_view>

namespace pmo::gui {

V14PatchBay::V14PatchBay(ui::PatchEditor& editor, ui::Theme& theme, const ui::FontSet& fonts,
                         ui::ModeTableEditor& modetable, ui::WavetablePicker& wavetable, ui::chrome::App& app,
                         ui::HostMode host_mode, ui::AudioMidiHost* audio_midi, std::size_t history_limit)
    : editor_(editor),
      theme_(theme),
      fonts_(fonts),
      history_(editor, history_limit),
      bay_(editor, theme, fonts),
      commands_(editor, history_, &bay_),
      inspector_(editor),
      settings_binding_(editor, &history_),
      host_mode_(host_mode),
      audio_midi_(audio_midi),
      modetable_(modetable),
      wavetable_(wavetable),
      app_(app) {
  const ui::AppSettingsLoad loaded = ui::load_user_settings();
  app_settings_ = loaded.settings;
  saved_settings_ = loaded.settings;
  if (loaded.loaded) ui::apply_app_settings(app_settings_, theme_);
  bay_.set_history(&history_);
  bay_.set_commands(&commands_);
  modetable_.set_history(&history_);
  wavetable_.set_history(&history_);
  bay_.set_on_open_editor([this](uint32_t id) { open_editor_for(id); });
  commands_.set_on_toast([this](std::string_view message) { app_.show_toast(message); });
  inspector_.set_history(&history_);
  inspector_.hooks().bypass_row = make_bypass_row(
      editor_, &history_, [this](std::string_view message) { app_.show_toast(message); });
  inspector_.hooks().open_editor = [this](uint32_t id) { open_editor_for(id); };
  inspector_.hooks().toast = [this](std::string_view message) { app_.show_toast(message); };
  inspector_.hooks().error = [this](std::string_view message) {
    app_.show_alert(ui::chrome::AlertKind::Error, message);
    app_.show_toast(message, ui::chrome::ToastKind::Error);
  };
  inspector_.hooks().draw_patch_tab = [this](const ui::Rect& rect) -> float {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    return settings_binding_
        .draw("inspector/patch_settings", rect, ui::Rect{0.0f, 0.0f, display.x, display.y}, settings_state_, theme_,
              fonts_)
        .height;
  };
  inspector_.hooks().draw_settings_tab = [this](const ui::Rect& rect) -> float {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ui::AppSettingsCallbacks callbacks;
    callbacks.on_change = [this] {
      if (on_settings_changed_) on_settings_changed_();
    };
    callbacks.on_commit = [this] { save_settings(); };
    return ui::draw_app_settings("settings/app", rect, ui::Rect{0.0f, 0.0f, display.x, display.y}, host_mode_,
                                 app_settings_, host_mode_ == ui::HostMode::Standalone ? audio_midi_ : nullptr,
                                 app_settings_state_, theme_, fonts_, callbacks)
        .height;
  };
  app_.set_history(&history_);
  app_.set_inspector_content([this] { return inspector_.content(theme_, fonts_); });
  shortcut_context_.editor = &editor_;
  shortcut_context_.history = &history_;
  shortcut_context_.commands = &commands_;
  shortcut_context_.bay = &bay_;
  shortcut_context_.editor_open = [this] { return modetable_.is_open() || wavetable_.is_open(); };
  shortcut_context_.close_editor = [this] {
    modetable_.close();
    wavetable_.close();
  };
  shortcut_context_.open_editor = [this](uint32_t id) { open_editor_for(id); };
  shortcut_context_.switch_bay = [this](int bay) {
    if (control_bay_) control_bay_->cancel_drag();
    app_.select_bay(ui::chrome::Bay(bay));
    focus_bay_requested_ = app_.bay() == ui::chrome::Bay::Control;
  };
  shortcut_context_.toggle_inspector = [this] {
    if (control_bay_) control_bay_->cancel_drag();
    app_.toggle_inspector();
  };
  shortcut_context_.on_history_shortcut = [this] {
    if (control_bay_) control_bay_->cancel_drag();
  };
  shortcut_context_.extra_menu_open = [this] {
    return bay_.popup_open() || (control_bay_ != nullptr && control_bay_->popup_open());
  };
  shortcut_context_.status = [this](std::string_view message) { app_.show_toast(message); };
}

void V14PatchBay::open_editor_for(uint32_t module) {
  const pmo::ModuleInfo* info = editor_.info_of(module);
  if (info == nullptr || info->type == nullptr) return;
  const std::string_view type = info->type;
  if (type == "modal") modetable_.open(module, 0);
  else if (type == "wavetable") wavetable_.open(module);
}

void V14PatchBay::release_on_exit_paths() {
  const int bay = int(app_.bay());
  const bool inspector = app_.inspector_open();
  const bool add_modal = bay_.add_module_modal_open();
  const bool context_menu = bay_.context_menu_open();
  const bool alert = app_.state().alert.visible;
  const bool editor_open = modetable_.is_open() || wavetable_.is_open();
  const uint64_t load_generation = app_.load_generation();
  if (path_snapshot_ready_ && control_bay_ != nullptr &&
      (bay != last_bay_ || inspector != last_inspector_ || add_modal != last_add_modal_ ||
       context_menu != last_context_menu_ || alert != last_alert_ || editor_open != last_editor_ ||
       load_generation != last_load_generation_))
    control_bay_->cancel_drag();
  path_snapshot_ready_ = true;
  last_bay_ = bay;
  last_inspector_ = inspector;
  last_add_modal_ = add_modal;
  last_context_menu_ = context_menu;
  last_alert_ = alert;
  last_editor_ = editor_open;
  last_load_generation_ = load_generation;
}

void V14PatchBay::draw(const ui::Rect& stage, const ui::Rect& viewport) {
  release_on_exit_paths();
  const bool editor_open = modetable_.is_open() || wavetable_.is_open();
  const bool external_block = editor_open || app_.state().alert.visible;
  if (control_bay_ != nullptr)
    control_bay_->set_input_blocked(external_block || bay_.add_module_modal_open() || bay_.context_menu_open());
  bay_.set_input_blocked(external_block);
  if (focus_bay_requested_) {
    focus_bay_requested_ = false;
    ImGui::ClearActiveID();
    ImGui::SetWindowFocus(static_cast<const char*>(nullptr));
    ImGui::SetWindowFocus();
    if (GImGui->NavWindow != nullptr) GImGui->NavWindow->NavLastIds[0] = 0;
    GImGui->NavId = 0;
  }
  if (app_.bay() == ui::chrome::Bay::Control) {
    if (control_bay_ == nullptr) return;
    inspector_.state().bay = ui::InspectorBay::Control;
    inspector_.state().selected_control_slot = control_bay_->state().selected_slot;
    control_bay_->draw("controlbay", stage, viewport, app_.inspector_open());
    return;
  }
  if (app_.bay() != ui::chrome::Bay::Patch) return;
  inspector_.state().bay = ui::InspectorBay::Patch;
  inspector_.state().selected_modules = bay_.selected_modules();
  inspector_.state().selected_cable = bay_.selected_cable();
  if (modetable_.is_open()) inspector_.state().open_editor_module = modetable_.module();
  else if (wavetable_.is_open()) inspector_.state().open_editor_module = wavetable_.module();
  else inspector_.state().open_editor_module = 0;
  bay_.draw("patchbay", stage);
}

void V14PatchBay::save_settings() {
  ui::AppSettings target = app_settings_;
  ui::AppSettingsLoad disk = ui::load_user_settings();
  if (disk.loaded) {
    if (app_settings_.theme_mode != saved_settings_.theme_mode) disk.settings.theme_mode = app_settings_.theme_mode;
    if (app_settings_.accent_light != saved_settings_.accent_light)
      disk.settings.accent_light = app_settings_.accent_light;
    if (app_settings_.accent_dark != saved_settings_.accent_dark)
      disk.settings.accent_dark = app_settings_.accent_dark;
    if (app_settings_.ui_scale != saved_settings_.ui_scale) disk.settings.ui_scale = app_settings_.ui_scale;
    if (app_settings_.storage_path != saved_settings_.storage_path)
      disk.settings.storage_path = app_settings_.storage_path;
    target = disk.settings;
  }
  std::string error;
  std::filesystem::path backup;
  if (!ui::save_user_settings(target, &error, &backup)) {
    app_.show_alert(ui::chrome::AlertKind::Error, error);
    app_.show_toast(error, ui::chrome::ToastKind::Error);
    return;
  }
  if (!backup.empty()) {
    app_.show_toast("Saved settings backup to " + backup.filename().string(), ui::chrome::ToastKind::Warning);
  }
  if (disk.loaded) {
    app_settings_ = target;
    ui::apply_app_settings(app_settings_, theme_);
  }
  saved_settings_ = target;
  if (on_settings_changed_) on_settings_changed_();
}

void V14PatchBay::handle_shortcuts() {
  shortcut_context_.patch_bay_active = app_.bay() == ui::chrome::Bay::Patch;
  shortcut_context_.preset_enabled = app_.state().preset_enabled;
  shortcut_context_.current_bay = int(app_.bay());
  ui::handle_patch_shortcuts(shortcut_context_);
}

void V14PatchBay::attach_controlbay(ui::ControlBayView& view) {
  control_bay_ = &view;
  view.set_history(&history_);
}

}
