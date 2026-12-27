// SPDX-License-Identifier: GPL-3.0-or-later
#include "v14_patchbay.h"

#include "file_panel.h"

#include <controlbay/controlbay.h>
#include <inspector/bypass.h>
#include <tad/popup_layer.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/registry.h>

#include <functional>
#include <optional>
#include <string_view>
#include <utility>

namespace pmo::gui {

namespace {

#if defined(__APPLE__)
constexpr bool kCommandKeyInMenus = true;
#else
constexpr bool kCommandKeyInMenus = false;
#endif

}

V14PatchBay::V14PatchBay(ui::PatchEditor& editor, ui::Theme& theme, const ui::FontSet& fonts,
                         ui::ModeTableEditor& modetable, ui::WavetablePicker& wavetable, ui::chrome::App& app,
                         ui::HostMode host_mode, ui::AudioMidiHost* audio_midi, std::size_t history_limit)
    : editor_(editor),
      theme_(theme),
      fonts_(fonts),
      history_(editor, history_limit),
      bay_(editor, theme, fonts),
      commands_(editor, history_, &bay_),
      layout_spacing_(editor, history_, commands_, bay_),
      inspector_(editor),
      settings_binding_(editor, &history_),
      host_mode_(host_mode),
      audio_midi_(audio_midi),
      modetable_(modetable),
      wavetable_(wavetable),
      curves_(editor),
      curve_edit_(editor),
      sequencer_(editor),
      segments_(editor),
      expression_(editor),
      app_(app),
      presets_(editor, app, theme, fonts) {
  const ui::AppSettingsLoad loaded = ui::load_user_settings();
  app_settings_ = loaded.settings;
  saved_settings_ = loaded.settings;
  if (loaded.loaded) ui::apply_app_settings(app_settings_, theme_);
  commands_.set_layout_spacing(app_settings_.layout_spacing);
  bay_.set_history(&history_);
  bay_.set_commands(&commands_);
  modetable_.set_history(&history_);
  modetable_.set_look({&theme_, &fonts_});
  wavetable_.set_look({&theme_, &fonts_});
  wavetable_.set_history(&history_);
  curves_.set_look({&theme_, &fonts_});
  curves_.set_history(&history_);
  curve_edit_.set_look({&theme_, &fonts_});
  curve_edit_.set_history(&history_);
  sequencer_.set_look({&theme_, &fonts_});
  sequencer_.set_history(&history_);
  segments_.set_look({&theme_, &fonts_});
  segments_.set_history(&history_);
  expression_.set_look({&theme_, &fonts_});
  expression_.set_history(&history_);
  bay_.set_on_open_editor([this](uint32_t id) { open_editor_for(id); });
  commands_.set_on_toast([this](std::string_view message) { app_.show_toast(message); });
  inspector_.set_history(&history_);
  inspector_.hooks().bypass_row = make_bypass_row(
      editor_, &history_, [this](std::string_view message) { app_.show_toast(message); });
  inspector_.hooks().layout_row = [this](float x, float y, float width, const ui::Rect& clip, const ui::Theme& theme,
                                         const ui::FontSet& fonts) {
    const float height = layout_spacing_.height(theme);
    const ui::Rect row{x, y, x + width, y + height};
    if (layout_spacing_.holds_input() || ui::inspector_visible(row, clip))
      layout_spacing_.draw(row, app_settings_.layout_spacing, theme, fonts);
    return height;
  };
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
    callbacks.note_keys = host_mode_ == ui::HostMode::Standalone ? app_.note_keys() : nullptr;
    if (file_panel_) callbacks.choose_folder = [this] { return choose_patch_folder(); };
    return ui::draw_app_settings("settings/app", rect, ui::Rect{0.0f, 0.0f, display.x, display.y}, host_mode_,
                                 app_settings_, host_mode_ == ui::HostMode::Standalone ? audio_midi_ : nullptr,
                                 app_settings_state_, theme_, fonts_, callbacks)
        .height;
  };
  presets_.set_folder([this] { return ui::expand_home(app_settings_.storage_path); });
  presets_.set_show_info([this] { inspector_.state().preset_tab = ui::PresetTab::Info; });
  inspector_.hooks().draw_info_tab = [this](const ui::Rect& rect) { return presets_.draw_info(rect); };
  inspector_.hooks().draw_create_tab = [this](const ui::Rect& rect) { return presets_.draw_create(rect); };
  app_.set_trash(native_trash());
  app_.set_history(&history_);
  app_.set_patch_folder([this] { return ui::expand_home(app_settings_.storage_path); });
  app_.set_on_redraw([this] {
    if (on_settings_changed_) on_settings_changed_();
  });
  set_file_panel(native_file_panel());
  commands_.set_on_starter_loaded([this] { app_.start_document(); });
  commands_.set_on_new_patch([this] { app_.request_new(); });
  app_.set_inspector_content([this] { return inspector_.content(theme_, fonts_); });
  app_.set_has_unapplied_draft([this] { return expression_.has_drafts(); });
  app_.set_draw_editors([this] { draw_editors(); });
  const bool standalone = host_mode_ == ui::HostMode::Standalone;
  shortcut_context_.keys = standalone ? ui::ShortcutKeys::ControlOrCommand : ui::ShortcutKeys::ControlOnly;
  app_.set_shortcut_keys(shortcut_context_.keys);
  if (standalone && kCommandKeyInMenus) commands_.set_command_key("CMD");
  shortcut_context_.editor = &editor_;
  shortcut_context_.history = &history_;
  shortcut_context_.commands = &commands_;
  shortcut_context_.bay = &bay_;
  shortcut_context_.editor_open = [this] { return editor_open(); };
  shortcut_context_.close_editor = [this] { close_editors(); };
  shortcut_context_.stop_note_keys = [this] {
    ui::NoteKeys* keys = app_.note_keys();
    if (keys == nullptr || !keys->on() || was_dragging_) return false;
    keys->set_on(false);
    return true;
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
    return app_.file_busy() || app_.state().alert.visible || ui::any_popup_open() || presets_.popup_open() ||
           bay_.popup_open() || (control_bay_ != nullptr && control_bay_->popup_open());
  };
  shortcut_context_.status = [this](std::string_view message) { app_.show_toast(message); };
}

void V14PatchBay::set_file_panel(ui::FilePanel panel) {
  file_panel_ = {};
  if (panel)
    file_panel_ = [weak = std::weak_ptr<V14PatchBay*>(alive_), panel = std::move(panel)](const ui::FileRequest& request,
                                                                                         ui::FileAnswer answer) {
      return panel(request, [weak, answer = std::move(answer)](std::optional<std::filesystem::path> path) {
        if (const auto self = weak.lock())
          (*self)->file_answers_.push_back([answer, path = std::move(path)] { answer(path); });
      });
    };
  app_.set_file_panel(file_panel_);
  ui::AskFile ask;
  if (file_panel_)
    ask = [this](ui::FilePurpose purpose, std::string name, std::function<void(const std::filesystem::path&)> chosen) {
      if (app_.file_busy() || app_.ask_panel(purpose, std::move(name), std::move(chosen))) return;
      app_.show_toast("THE FILE WINDOW DID NOT OPEN. TRY AGAIN", ui::chrome::ToastKind::Error);
    };
  modetable_.set_ask_file(ask);
  wavetable_.set_ask_file(std::move(ask));
}

void V14PatchBay::take_file_answers() {
  const std::vector<std::function<void()>> answers = std::exchange(file_answers_, {});
  for (const auto& answer : answers) answer();
  if (presets_.poll() && on_settings_changed_) on_settings_changed_();
}

bool V14PatchBay::choose_patch_folder() {
  if (!file_panel_ || app_.file_busy()) return true;
  const std::weak_ptr<V14PatchBay*> weak = alive_;
  app_.ask_panel(ui::FilePurpose::ChooseFolder, {}, [weak](const std::filesystem::path& path) {
    const auto self = weak.lock();
    if (!self || path.empty()) return;
    (*self)->app_settings_.storage_path = ui::shorten_home(path);
    (*self)->save_settings();
  });
  return true;
}

bool V14PatchBay::canvas_blocked() const {
  return app_.bay() != ui::chrome::Bay::Patch || app_.state().alert.visible || app_.file_busy() ||
         editor_open() || bay_.add_module_modal_open() || bay_.context_menu_open() ||
         bay_.popup_open() || ui::any_popup_open();
}

void V14PatchBay::pinch(float x, float y, float factor) {
  if (canvas_blocked() || !stage_.contains(x, y)) return;
  const float s = theme_.scale();
  const auto behavior = ui::InspectorBehavior::Overlay;
  if (ui::chrome::inspector_shell_rect(stage_, app_.inspector_open(), behavior, s).contains(x, y)) return;
  bay_.zoom_at({x, y}, factor);
}

void V14PatchBay::open_editor_for(uint32_t module) {
  const pmo::ModuleInfo* info = editor_.info_of(module);
  if (info == nullptr || info->type == nullptr) return;
  const std::string_view type = info->type;
  if (type != "modal" && type != "wavetable" && type != "curve" && type != "sequencer" &&
      type != "segments" && type != "expression" && !ui::CurveEditor::edits(type))
    return;
  close_editors();
  if (type == "modal") modetable_.open(module, 0);
  else if (type == "wavetable") wavetable_.open(module);
  else if (type == "curve") curve_edit_.open(module);
  else if (type == "sequencer") sequencer_.open(module);
  else if (type == "segments") segments_.open(module);
  else if (type == "expression") expression_.open(module);
  else curves_.open(module);
}

bool V14PatchBay::editor_open() const {
  return modetable_.is_open() || wavetable_.is_open() || curves_.is_open() || curve_edit_.is_open() ||
         sequencer_.is_open() || segments_.is_open() || expression_.is_open();
}

void V14PatchBay::close_editors() {
  modetable_.close();
  wavetable_.close();
  curves_.close();
  curve_edit_.close();
  sequencer_.close();
  segments_.close();
  expression_.close();
}

void V14PatchBay::draw_editors() {
  const int frame = ImGui::GetFrameCount();
  if (editors_drawn_frame_ == frame) return;
  editors_drawn_frame_ = frame;
  const bool blocked = app_.file_question_open();
  const bool keys_blocked = app_.state().alert.visible || blocked;
  modetable_.set_blocked(blocked);
  wavetable_.set_blocked(blocked);
  curves_.set_blocked(blocked);
  curve_edit_.set_blocked(blocked);
  sequencer_.set_blocked(blocked);
  segments_.set_blocked(blocked);
  expression_.set_blocked(blocked);
  curve_edit_.set_keys_blocked(keys_blocked);
  sequencer_.set_keys_blocked(keys_blocked);
  segments_.set_keys_blocked(keys_blocked);
  expression_.set_keys_blocked(keys_blocked);
  modetable_.draw("Mode Table");
  wavetable_.draw("Wavetable");
  curves_.draw("Curve");
  curve_edit_.draw("Curve Edit");
  sequencer_.draw("Sequencer");
  segments_.draw("Segments");
  expression_.draw("Expression");
}

void V14PatchBay::release_on_exit_paths() {
  const int bay = int(app_.bay());
  const bool inspector = app_.inspector_open();
  const bool add_modal = bay_.add_module_modal_open();
  const bool context_menu = bay_.context_menu_open();
  const bool alert = app_.state().alert.visible;
  const bool editor_open = this->editor_open();
  const uint64_t load_generation = app_.load_generation();
  const bool popup = add_modal || context_menu || alert || editor_open || app_.file_question_open() || presets_.popup_open();
  if (last_popup_ && !popup) ui::drop_focus();
  last_popup_ = popup;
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
  const bool path_was_ready = path_snapshot_ready_;
  const bool loaded = !path_snapshot_ready_ || app_.load_generation() != last_load_generation_ ||
                      editor_.other_patches() != last_other_patches_;
  last_other_patches_ = editor_.other_patches();
  release_on_exit_paths();
  stage_ = stage;
  was_dragging_ = bay_.drag_active();
  question_was_open_ = app_.file_question_open();
  const ui::Rect uncovered = ui::chrome::uncovered_stage_rect(stage, app_.inspector_open(),
                                                              ui::InspectorBehavior::Overlay, theme_.scale());
  modetable_.set_area(uncovered);
  wavetable_.set_area(uncovered);
  curves_.set_area(uncovered);
  curve_edit_.set_area(uncovered);
  sequencer_.set_area(uncovered);
  segments_.set_area(uncovered);
  expression_.set_area(uncovered);
  const bool keys_blocked = app_.state().alert.visible || app_.file_question_open();
  curve_edit_.set_keys_blocked(keys_blocked);
  sequencer_.set_keys_blocked(keys_blocked);
  segments_.set_keys_blocked(keys_blocked);
  expression_.set_keys_blocked(keys_blocked);
  bay_.set_uncovered_area(uncovered);
  bay_.set_snap_to_grid(app_settings_.snap_to_grid);
  commands_.set_layout_spacing(app_settings_.layout_spacing);
  if (loaded) {
    layout_spacing_.stop();
    bay_.clear_watched();
    bay_.fit_on_next_draw();
    if (path_was_ready) {
      close_editors();
      expression_.forget_drafts();
    }
  }
  if (app_.bay() != ui::chrome::Bay::Patch) close_editors();
  if (app_.bay() != ui::chrome::Bay::Preset) presets_.left();
  const bool editor_open = this->editor_open();
  const bool external_block = editor_open || app_.state().alert.visible || app_.file_question_open();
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
    bay_.clear_watched();
    if (control_bay_ == nullptr) return;
    inspector_.state().bay = ui::InspectorBay::Control;
    inspector_.state().selected_control_slot = control_bay_->state().selected_slot;
    control_bay_->draw("controlbay", stage, viewport, app_.inspector_open());
    return;
  }
  if (app_.bay() == ui::chrome::Bay::Preset) {
    bay_.clear_watched();
    inspector_.state().bay = ui::InspectorBay::Preset;
    presets_.set_input_blocked(external_block);
    presets_.draw(stage);
    return;
  }
  inspector_.state().bay = ui::InspectorBay::Patch;
  inspector_.state().selected_modules = bay_.selected_modules();
  inspector_.state().selected_cable = bay_.selected_cable();
  if (modetable_.is_open()) inspector_.state().open_editor_module = modetable_.module();
  else if (wavetable_.is_open()) inspector_.state().open_editor_module = wavetable_.module();
  else if (curve_edit_.is_open()) inspector_.state().open_editor_module = curve_edit_.module();
  else if (sequencer_.is_open()) inspector_.state().open_editor_module = sequencer_.module();
  else if (segments_.is_open()) inspector_.state().open_editor_module = segments_.module();
  else if (expression_.is_open()) inspector_.state().open_editor_module = expression_.module();
  else inspector_.state().open_editor_module = curves_.is_open() ? curves_.module() : 0;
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
    if (app_settings_.layout_spacing != saved_settings_.layout_spacing)
      disk.settings.layout_spacing = app_settings_.layout_spacing;
    if (app_settings_.snap_to_grid != saved_settings_.snap_to_grid) disk.settings.snap_to_grid = app_settings_.snap_to_grid;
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

void V14PatchBay::keep_layout_spacing() {
  layout_spacing_.after_frame(ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::GetIO().AppFocusLost);
  if (layout_spacing_.take_change()) save_settings();
}

void V14PatchBay::leave() {
  bay_.clear_watched();
  layout_spacing_.stop();
  if (layout_spacing_.take_change()) save_settings();
}

void V14PatchBay::handle_shortcuts() {
  keep_layout_spacing();
  if (question_was_open_) return;
  shortcut_context_.patch_bay_active = app_.bay() == ui::chrome::Bay::Patch;
  shortcut_context_.current_bay = int(app_.bay());
  ui::handle_patch_shortcuts(shortcut_context_);
}

void V14PatchBay::attach_controlbay(ui::ControlBayView& view) {
  control_bay_ = &view;
  view.set_history(&history_);
}

}
