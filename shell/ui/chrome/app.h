// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrome/alert.h>
#include <chrome/inspector_shell.h>
#include <chrome/switcher.h>
#include <chrome/topbar.h>
#include <patchbay/patch_editor.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/theme.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace pmo::ui {
class PatchHistory;
}

namespace pmo::ui::chrome {

struct AppState {
  int bay = int(Bay::Patch);
  bool inspector_open = true;
  bool preset_enabled = false;
  AlertState alert;
  std::string toast;
  ToastKind toast_kind = ToastKind::Info;
  float toast_remaining = 0.0f;
  std::array<char, 512> file_path{};
  TooltipState unsaved_tooltip;
  TooltipState preset_tooltip;
};

class App {
 public:
  explicit App(PatchEditor& editor);

  AppState& state() { return state_; }
  const AppState& state() const { return state_; }

  void set_file_path(std::string_view path);
  std::string file_path() const;
  void set_on_loaded(std::function<void()> callback) { on_loaded_ = std::move(callback); }
  void set_history(PatchHistory* history) { history_ = history; }
  void set_inspector_content(std::function<InspectorContent()> content) { inspector_content_ = std::move(content); }

  bool open_file();
  bool save_file();
  bool unsaved() const;
  void mark_saved();
  uint64_t load_generation() const { return load_generation_; }

  void show_alert(AlertKind kind, std::string_view message);
  void dismiss_alert();
  void show_toast(std::string_view message, ToastKind kind = ToastKind::Info);
  void clear_toast();
  bool update(float seconds);

  void select_bay(Bay bay);
  Bay bay() const { return Bay(state_.bay); }
  bool inspector_open() const { return state_.inspector_open; }
  void toggle_inspector() { state_.inspector_open = !state_.inspector_open; }
  void set_inspector_open(bool open) { state_.inspector_open = open; }

  gui::Rect workspace_rect(float width, float height, const Theme& theme) const;
  gui::Rect stage_rect(float width, float height, const Theme& theme) const;
  void draw(const Theme& theme, const FontSet& fonts, float width, float height,
            const std::function<void(const gui::Rect& stage)>& draw_bay = {});

 private:
  void fail(std::string message);

  PatchEditor& ed_;
  AppState state_;
  std::function<void()> on_loaded_;
  std::function<InspectorContent()> inspector_content_;
  PatchHistory* history_ = nullptr;
  uint64_t saved_revision_ = 0;
  uint64_t load_generation_ = 0;
  std::string saved_text_;
  bool baseline_set_ = false;
  float topbar_h_ = 0.0f;
};

}
