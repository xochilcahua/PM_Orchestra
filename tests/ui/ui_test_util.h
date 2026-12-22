// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

namespace uitest {

inline std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
inline void spit(const std::string& path, const std::string& text) {
  std::ofstream f(path, std::ios::binary);
  f << text;
}
inline bool update_expected() {
  const char* v = std::getenv("PMO_UPDATE_EXPECTED");
  return v && *v && std::string(v) != "0";
}
inline bool matches_file(const std::string& actual, const std::string& path) {
  if (update_expected()) spit(path, actual);
  return slurp(path) == actual;
}

inline void ctrl_click(pmo::gui::Ui& ui, const std::string& widget) {
  ui.key(ImGuiMod_Ctrl, true);
  ui.click(widget);
  ui.key(ImGuiMod_Ctrl, false);
  ui.settle();
}
inline void enter_text(pmo::gui::Ui& ui, const std::string& text) {
  ui.type_text(text);
  ui.settle();
  ui.key(ImGuiKey_Enter, true);
  ui.step();
  ui.key(ImGuiKey_Enter, false);
  ui.settle();
}

}
