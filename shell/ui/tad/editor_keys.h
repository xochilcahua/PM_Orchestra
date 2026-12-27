// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>
#include <imgui_internal.h>

#include <cstdint>

namespace pmo::ui {

inline bool editor_has_keyboard(bool blocked) {
  if (blocked || !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) return false;
  const ImGuiContext& g = *ImGui::GetCurrentContext();
  if (g.HoveredWindow == nullptr || g.HoveredWindow->RootWindow == g.CurrentWindow->RootWindow) return true;
  return g.HoveredIdPreviousFrame == 0 || ImGui::GetKeyOwner(ImGuiKey_UpArrow) != g.HoveredIdPreviousFrame;
}

class HeldKeyEdit {
 public:
  bool starts_undo_step(ImGuiKey key, uint64_t revision) {
    if (ImGui::IsKeyPressed(key, false)) key_ = ImGuiKey_None;
    return key != key_ || revision != revision_;
  }

  void committed(ImGuiKey key, uint64_t revision) {
    key_ = key;
    revision_ = revision;
  }

 private:
  ImGuiKey key_ = ImGuiKey_None;
  uint64_t revision_ = 0;
};

}
