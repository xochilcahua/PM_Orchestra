// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>

#include <array>

namespace pmo::ui {

class OpeningInput {
 public:
  void arm();
  void update();
  bool pressed(ImGuiKey key, bool repeat = true) const;
  bool enter(bool repeat = true) const;
  bool clicked() const;
  bool holds_activation() const;

 private:
  static constexpr std::array<ImGuiKey, 10> kKeys{
      ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space, ImGuiKey_Escape,   ImGuiKey_Tab,
      ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_Home,  ImGuiKey_End, ImGuiKey_MouseLeft};

  bool held(ImGuiKey key) const;

  std::array<bool, kKeys.size()> held_{};
  bool armed_ = false;
  double opened_at_ = -1.0e9;
};

}
