// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/engine.h>

#include <cstdint>
#include <string>
#include <vector>

namespace pmo::render {

struct ScriptItem {
  int frame = 0;
  bool midi = false;
  bool mpe = false;
  uint8_t status = 0;
  uint8_t data1 = 0;
  uint8_t data2 = 0;
  Event event{};
};

std::vector<ScriptItem> parse_script(const std::string& text);
std::vector<Event> parse_notes(const std::string& text);

}
