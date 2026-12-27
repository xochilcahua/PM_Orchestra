// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>
#include <pugl/pugl.h>

#include <cstdint>
#include <map>
#include <set>

namespace pmo::gui {

struct ImGuiPuglInput {
  std::map<uint32_t, ImGuiKey> held_keys;
  std::set<uint32_t> seen_presses;
  uint32_t held_buttons = 0;

  void handle(const PuglEvent& event, ImGuiIO& io, float scale, bool repeat = false);
  void release_keys(ImGuiIO& io);
  void press_chord(ImGuiIO& io, uint32_t mods, ImGuiKey key);

 private:
  void key_event(const PuglKeyEvent& event, ImGuiIO& io);
  void button_event(const PuglButtonEvent& event, ImGuiIO& io, float scale);
};

}
