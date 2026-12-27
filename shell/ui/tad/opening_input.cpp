// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/opening_input.h>

namespace pmo::ui {

void OpeningInput::arm() { armed_ = true; }

void OpeningInput::update() {
  if (armed_) {
    const ImGuiIO& io = ImGui::GetIO();
    const bool by_left_click = io.MouseClickedTime[0] > io.MouseClickedTime[1];
    opened_at_ = by_left_click ? ImGui::GetTime() : -1.0e9;
  }
  for (size_t i = 0; i < kKeys.size(); ++i) held_[i] = (armed_ || held_[i]) && ImGui::IsKeyDown(kKeys[i]);
  armed_ = false;
}

bool OpeningInput::held(ImGuiKey key) const {
  for (size_t i = 0; i < kKeys.size(); ++i)
    if (kKeys[i] == key) return held_[i];
  return false;
}

bool OpeningInput::pressed(ImGuiKey key, bool repeat) const { return !held(key) && ImGui::IsKeyPressed(key, repeat); }

bool OpeningInput::enter(bool repeat) const {
  return pressed(ImGuiKey_Enter, repeat) || pressed(ImGuiKey_KeypadEnter, repeat);
}

bool OpeningInput::clicked() const {
  if (held(ImGuiKey_MouseLeft) || !ImGui::IsMouseClicked(0)) return false;
  const bool second_of_two = ImGui::GetMouseClickedCount(0) > 1;
  return !second_of_two || ImGui::GetTime() - opened_at_ > double(ImGui::GetIO().MouseDoubleClickTime);
}

bool OpeningInput::holds_activation() const {
  return held(ImGuiKey_Enter) || held(ImGuiKey_KeypadEnter) || held(ImGuiKey_Space);
}

}
