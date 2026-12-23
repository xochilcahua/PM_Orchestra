// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/app.h>

#include <file_write.h>
#include <patchbay/history.h>
#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace pmo::ui::chrome {

namespace {

std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::string file_name(std::string_view path) {
  const size_t at = path.find_last_of("/\\");
  return std::string(at == std::string_view::npos ? path : path.substr(at + 1));
}

constexpr ImGuiWindowFlags kOverlayFlags =
    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus |
    ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
    ImGuiWindowFlags_NoFocusOnAppearing;
constexpr ImGuiWindowFlags kUiFlags = kOverlayFlags & ~ImGuiWindowFlags_NoBringToFrontOnFocus;

}

App::App(PatchEditor& editor) : ed_(editor) {
  const char* initial = "patch.json";
  std::copy(initial, initial + std::strlen(initial) + 1, state_.file_path.begin());
}

void App::set_file_path(std::string_view path) {
  state_.file_path.fill('\0');
  const size_t n = std::min(path.size(), state_.file_path.size() - 1);
  std::copy_n(path.data(), n, state_.file_path.begin());
  state_.file_path[n] = '\0';
}

std::string App::file_path() const { return std::string(state_.file_path.data()); }

void App::fail(std::string message) {
  ed_.set_message(message);
  show_alert(AlertKind::Error, message);
  show_toast(message, ToastKind::Error);
}

bool App::open_file() {
  const std::string path = file_path();
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    fail("Cannot open " + path);
    return false;
  }
  const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  LoadResult loaded;
  if (history_ != nullptr) {
    history_->group("OPEN " + upper(file_name(path)), [&] { loaded = ed_.load(text); });
  } else {
    loaded = ed_.load(text);
  }
  if (!loaded.ok) {
    ed_.set_message(loaded.error);
    show_alert(AlertKind::Error, loaded.error);
    show_toast(loaded.error, ToastKind::Error);
    return false;
  }
  ++load_generation_;
  if (on_loaded_) on_loaded_();
  mark_saved();
  show_toast("OPENED " + upper(file_name(path)), ToastKind::Info);
  return true;
}

bool App::save_file() {
  const std::string path = file_path();
  const std::string text = ed_.save();
  std::string error;
  if (!write_file_atomic(path, text, error)) {
    std::error_code ec;
    const std::filesystem::path target(path);
    const bool parent_ok = !target.has_parent_path() || std::filesystem::is_directory(target.parent_path(), ec);
    fail(parent_ok ? error : ("Cannot write " + path));
    return false;
  }
  ed_.clear_message();
  mark_saved();
  show_toast("SAVED " + upper(file_name(path)), ToastKind::Info);
  return true;
}

bool App::unsaved() const {
  if (!baseline_set_) return false;
  if (ed_.edit_revision() == saved_revision_) return false;
  return ed_.save() != saved_text_;
}

void App::mark_saved() {
  saved_revision_ = ed_.edit_revision();
  saved_text_ = ed_.save();
  baseline_set_ = true;
}

void App::show_alert(AlertKind kind, std::string_view message) {
  pmo::ui::chrome::show_alert(state_.alert, kind, message);
}

void App::dismiss_alert() { clear_alert(state_.alert); }

void App::show_toast(std::string_view message, ToastKind kind) {
  if (message.empty()) {
    clear_toast();
    return;
  }
  state_.toast = std::string(message);
  state_.toast_kind = kind;
  state_.toast_remaining = 2.4f;
}

void App::clear_toast() {
  state_.toast.clear();
  state_.toast_kind = ToastKind::Info;
  state_.toast_remaining = 0.0f;
}

bool App::update(float seconds) {
  if (state_.toast.empty() || state_.toast_remaining <= 0.0f || seconds <= 0.0f) return false;
  state_.toast_remaining -= seconds;
  if (state_.toast_remaining > 0.0f) return false;
  clear_toast();
  return true;
}

void App::select_bay(Bay bay) {
  if (bay == Bay::Preset && !state_.preset_enabled) return;
  state_.bay = int(bay);
}

gui::Rect App::workspace_rect(float width, float height, const Theme& theme) const {
  const float top = topbar_h_ > 0.0f ? topbar_h_ : topbar_height(theme);
  const float alert_h = state_.alert.visible ? alert_banner_height(theme) : 0.0f;
  return {0.0f, top + alert_h, width, height};
}

gui::Rect App::stage_rect(float width, float height, const Theme& theme) const {
  const gui::Rect workspace = workspace_rect(width, height, theme);
  const InspectorBehavior behavior = bay() == Bay::Preset ? InspectorBehavior::Reflow : InspectorBehavior::Overlay;
  return inspector_stage_rect(workspace, state_.inspector_open, behavior, theme.scale());
}

void App::draw(const Theme& theme, const FontSet& fonts, float width, float height,
               const std::function<void(const gui::Rect& stage)>& draw_bay) {
  if (!baseline_set_) {
    saved_revision_ = ed_.edit_revision();
    saved_text_ = ed_.save();
    baseline_set_ = true;
  }
  const float s = theme.scale();
  const float top_h = topbar_height(theme, fonts, width);
  topbar_h_ = top_h;
  const float alert_h = state_.alert.visible ? alert_banner_height(theme) : 0.0f;
  const gui::Rect workspace = workspace_rect(width, height, theme);
  const gui::Rect stage = stage_rect(width, height, theme);
  const bool use_root = ImGui::GetCurrentWindowRead()->IsFallbackWindow;
  ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(width, height),
                                                to_u32(theme.colors().color.bg));
  if (draw_bay) {
    if (use_root) {
      ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
      ImGui::SetNextWindowSize(ImVec2(width, height));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
      if (ImGui::Begin("##pmo_v14_bay_host", nullptr, kOverlayFlags)) {
        ImGui::SetCursorScreenPos(ImVec2(std::max(0.0f, width - 1.0f), std::max(0.0f, height - 1.0f)));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::SetCursorScreenPos(ImVec2(0.0f, 0.0f));
        draw_bay(stage);
      }
      ImGui::End();
      ImGui::PopStyleVar(2);
    } else {
      draw_bay(stage);
    }
  }

  ImGuiIO& io = ImGui::GetIO();
  if (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper) {
    if (ImGui::IsKeyPressed(ImGuiKey_N, false) || ImGui::IsKeyPressed(ImGuiKey_RightBracket, false))
      state_.inspector_open = !state_.inspector_open;
  }

  const InspectorBehavior behavior = bay() == Bay::Preset ? InspectorBehavior::Reflow : InspectorBehavior::Overlay;
  const gui::Rect handle = inspector_handle_rect(workspace, state_.inspector_open, behavior, s);
  float inspector_x0 = handle.x0 - 2.0f * s;
  if (inspector_x0 < 0.0f) inspector_x0 = 0.0f;
  if (inspector_x0 < width && workspace.y1 > workspace.y0) {
    ImGui::SetNextWindowPos(ImVec2(inspector_x0, workspace.y0));
    ImGui::SetNextWindowSize(ImVec2(width - inspector_x0, workspace.h()));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##pmo_t3_inspector", nullptr, use_root ? kUiFlags : kOverlayFlags)) {
      InspectorShellState shell_state;
      shell_state.open = state_.inspector_open;
      shell_state.behavior = behavior;
      const InspectorContent content = inspector_content_ ? inspector_content_() : InspectorContent{};
      const InspectorShellResult ir = draw_inspector_shell("inspector", workspace, shell_state, theme, fonts, content);
      if (ir.toggled) state_.inspector_open = !state_.inspector_open;
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
  }

  if (state_.alert.visible) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, top_h));
    ImGui::SetNextWindowSize(ImVec2(width, alert_h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##pmo_t3_alert", nullptr, use_root ? kUiFlags : kOverlayFlags)) {
      const gui::Rect banner{0.0f, top_h, width, top_h + alert_h};
      const AlertResult ar = draw_alert_banner("alert", banner, state_.alert, theme, fonts);
      pmo::gui::name_rect("file/message", banner);
      if (ar.dismissed) clear_alert(state_.alert);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
  }

  TopbarResult topbar_result;
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(width, top_h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  if (ImGui::Begin("##pmo_t3_topbar", nullptr, use_root ? kUiFlags : kOverlayFlags)) {
    TopbarState ts;
    ts.patch_name = ed_.patch().name && !ed_.patch().name->empty() ? *ed_.patch().name : std::string("NO PRESET");
    ts.unsaved = unsaved();
    ts.toast = state_.toast;
    ts.toast_kind = state_.toast_kind;
    ts.bay = state_.bay;
    ts.preset_enabled = state_.preset_enabled;
    ts.file_path = state_.file_path.data();
    ts.file_path_size = int(state_.file_path.size());
    const TopbarResult tr = draw_topbar("topbar", {0.0f, 0.0f, width, top_h}, ts, state_.inspector_open, theme, fonts);
    topbar_result = tr;
    state_.bay = ts.bay;
    state_.file_path[state_.file_path.size() - 1] = '\0';
    const bool open_clicked = tr.open_clicked;
    const bool save_clicked = tr.save_clicked;
    if (open_clicked) open_file();
    if (save_clicked) save_file();
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
  if (!io.WantTextInput && !io.KeyAlt && (io.KeyCtrl || io.KeySuper) &&
      ImGui::IsKeyPressed(ImGuiKey_S, ImGuiInputFlags_None, ImGuiKeyOwner_NoOwner))
    save_file();

  if (topbar_result.unsaved_visible) {
    draw_tooltip("topbar/unsaved_tooltip", state_.unsaved_tooltip, topbar_result.unsaved_rect, "Unsaved changes",
                 theme, fonts, gui::Rect{0.0f, 0.0f, width, height});
  } else {
    hide_tooltip(state_.unsaved_tooltip);
  }

  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const gui::Rect preset = topbar_result.preset_rect;
  const bool preset_hover = !state_.preset_enabled && preset.w() > 0.0f && mouse.x >= preset.x0 &&
                            mouse.x < preset.x1 && mouse.y >= preset.y0 && mouse.y < preset.y1;
  if (preset_hover || topbar_result.preset_blocked) {
    draw_tooltip("topbar/preset_tooltip", state_.preset_tooltip, preset, "Preset Bay comes later", theme, fonts,
                 gui::Rect{0.0f, 0.0f, width, height});
  } else {
    hide_tooltip(state_.preset_tooltip);
  }
}

}
