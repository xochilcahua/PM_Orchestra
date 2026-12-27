// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/app.h>

#include <tad/popup_layer.h>
#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <system_error>

namespace pmo::ui::chrome {

namespace {

constexpr ImGuiWindowFlags kOverlayFlags =
    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus |
    ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
    ImGuiWindowFlags_NoFocusOnAppearing;
constexpr ImGuiWindowFlags kUiFlags = kOverlayFlags & ~ImGuiWindowFlags_NoBringToFrontOnFocus;

}

App::App(PatchEditor& editor) : ed_(editor), alive_(std::make_shared<App*>(this)) {}

void App::run_file_command() {
  if (!command_) return;
  if (ImGui::GetIO().WantTextInput && !typing_ended_) {
    typing_ended_ = true;
    ImGui::ClearActiveID();
    if (on_redraw_) on_redraw_();
    return;
  }
  typing_ended_ = false;
  switch (*std::exchange(command_, std::nullopt)) {
    case FileCommand::New: request_new(); break;
    case FileCommand::Open: request_open(); break;
    case FileCommand::Save: request_save(); break;
    case FileCommand::SaveAs: request_save_as(); break;
  }
}

bool App::unsaved() const {
  if (!baseline_set_) return false;
  return patch_unsaved() || (has_unapplied_draft_ && has_unapplied_draft_());
}

bool App::patch_unsaved() const {
  if (!baseline_set_) return false;
  const uint64_t rev = ed_.edit_revision();
  if (rev == saved_revision_) return false;
  if (rev != checked_revision_) {
    checked_revision_ = rev;
    checked_unsaved_ = ed_.saved_json() != saved_text_;
  }
  return checked_unsaved_;
}

void App::mark_saved() {
  saved_revision_ = ed_.edit_revision();
  saved_text_ = ed_.saved_json();
  checked_revision_ = UINT64_MAX;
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
    saved_text_ = ed_.saved_json();
    checked_revision_ = UINT64_MAX;
    baseline_set_ = true;
  }
  if (ed_.host_loads() != seen_host_loads_) {
    const FileState now = file_state();
    seen_host_loads_ = ed_.host_loads();
    if (now.path.empty()) forget_file();
    saved_text_ = now.saved_text;
    saved_revision_ = UINT64_MAX;
    checked_revision_ = UINT64_MAX;
  }
  const float s = theme.scale();
  const float top_h = topbar_height(theme, fonts, width, note_keys_ != nullptr && note_keys_->on());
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

  const InspectorBehavior behavior = bay() == Bay::Preset ? InspectorBehavior::Reflow : InspectorBehavior::Overlay;
  if (workspace.w() > 0.0f && workspace.h() > 0.0f) {
    InspectorShellState shell_state;
    shell_state.open = state_.inspector_open;
    shell_state.behavior = behavior;
    shell_state.tooltip = state_.handle_tooltip;
    const ImGuiWindowFlags flags = use_root ? kUiFlags : kOverlayFlags;
    auto in_window = [&](const char* name, const gui::Rect& r, const std::function<void()>& body) {
      ImGui::SetNextWindowPos(ImVec2(r.x0, r.y0));
      ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, r.w()), std::max(1.0f, r.h())));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
      if (ImGui::Begin(name, nullptr, flags)) body();
      ImGui::End();
      ImGui::PopStyleVar(3);
    };
    const InspectorContent content = inspector_content_ ? inspector_content_() : InspectorContent{};
    in_window("##pmo_t3_inspector", inspector_panel_window_rect(workspace, shell_state.open, behavior, s),
              [&] { draw_inspector_panel("inspector", workspace, shell_state, theme, content); });
    in_window("##pmo_t3_inspector_handle", inspector_handle_window_rect(workspace, shell_state.open, behavior, s), [&] {
      if (draw_inspector_handle("inspector", workspace, shell_state, theme, fonts).toggled)
        state_.inspector_open = !state_.inspector_open;
    });
    state_.handle_tooltip = shell_state.tooltip;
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
    if (note_keys_ != nullptr && note_keys_->on()) ts.first_note = note_keys_->first_note();
    const TopbarResult tr = draw_topbar("topbar", {0.0f, 0.0f, width, top_h}, ts, state_.inspector_open, theme, fonts);
    topbar_result = tr;
    state_.bay = ts.bay;
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
  const bool blocked = file_busy() || state_.alert.visible || any_popup_open();
  auto pressed = [](ImGuiKey key) {
    return ImGui::IsKeyPressed(key, ImGuiInputFlags_None, ImGuiKeyOwner_NoOwner);
  };
  auto pressed_and_free = [](ImGuiKey key) {
    return ImGui::GetKeyOwner(key) == ImGuiKeyOwner_NoOwner && ImGui::IsKeyPressed(key, false);
  };
  if (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper && !blocked) {
    if (pressed_and_free(ImGuiKey_P) || pressed_and_free(ImGuiKey_N) || pressed_and_free(ImGuiKey_RightBracket))
      state_.inspector_open = !state_.inspector_open;
  }
  if (!blocked && !io.KeyAlt && shortcut_held(held_keys(io), shortcut_keys_)) {
    if (pressed(ImGuiKey_S)) run(io.KeyShift ? FileCommand::SaveAs : FileCommand::Save);
    if (!io.KeyShift && pressed(ImGuiKey_O)) run(FileCommand::Open);
    if (!io.KeyShift && !io.WantTextInput && !ImGui::IsAnyMouseDown() && pressed(ImGuiKey_N)) run(FileCommand::New);
    if (!io.KeyShift && note_keys_ != nullptr && !io.WantTextInput && pressed(ImGuiKey_K))
      note_keys_->set_on(!note_keys_->on());
  }
  run_file_command();
  if (draw_editors_) draw_editors_();

  if (question_ != FileQuestion::None) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##pmo_file_question", nullptr, kUiFlags)) {
      bring_window_to_front();
      draw_question(theme, fonts, gui::Rect{0.0f, 0.0f, width, height});
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
  }

  if (topbar_result.unsaved_visible) {
    draw_tooltip("topbar/unsaved_tooltip", state_.unsaved_tooltip, topbar_result.unsaved_rect, "Unsaved changes",
                 theme, fonts, gui::Rect{0.0f, 0.0f, width, height});
  } else {
    hide_tooltip(state_.unsaved_tooltip);
  }
  if (topbar_result.keys_visible) {
    draw_tooltip("topbar/keys_tooltip", state_.keys_tooltip, topbar_result.keys_rect, kNoteKeysHelp, theme, fonts,
                 gui::Rect{0.0f, 0.0f, width, height});
  } else {
    hide_tooltip(state_.keys_tooltip);
  }
}

}
