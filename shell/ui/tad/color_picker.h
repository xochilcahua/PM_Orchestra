// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using gui::Rect;

std::string hsv_to_hex(float h, float s, float v);
void hex_to_hsv(std::string_view hex, float& h, float& s, float& v);

struct ColorPickerState {
  float h = 0.0f;
  float s = 1.0f;
  float v = 1.0f;
  std::string hex = "#C93B2B";
  std::string hex_input = "#C93B2B";
  bool drag_sv = false;
  bool drag_hue = false;
  bool request_focus = false;
};

void open_color_picker(ColorPickerState& state, std::string_view current_hex);
Rect draw_color_picker(const char* id, float x, float y, ColorPickerState& state,
                       const std::vector<std::string>& swatches, const Theme& theme, const FontSet& fonts,
                       const Rect& viewport);

}
