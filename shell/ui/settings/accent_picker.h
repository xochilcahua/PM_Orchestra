// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/color_picker.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using gui::Rect;

const std::vector<std::string>& accent_swatches();

struct AccentPickerState {
  bool open = false;
  ColorPickerState picker;
  Rect trigger_rect{};
};

struct AccentPickerResult {
  bool changed = false;
  bool open = false;
  std::string hex;
};

void open_accent_picker(AccentPickerState& state, std::string_view current_hex);
void close_accent_picker(AccentPickerState& state);
bool draw_accent_trigger(const char* id, const Rect& rect, AccentPickerState& state, std::string_view current_hex,
                         const Theme& theme, const FontSet& fonts);
AccentPickerResult draw_accent_popover(const char* id, AccentPickerState& state, std::string_view current_hex,
                                       const Theme& theme, const FontSet& fonts, const Rect& viewport);

}
