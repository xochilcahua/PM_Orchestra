// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/theme.h>

namespace pmo::ui::chrome {

using gui::Rect;

enum class Bay : int { Control = 0, Patch = 1, Preset = 2 };
inline constexpr int kBayCount = 3;

const char* bay_label(Bay bay);

struct BaySwitcherState {
  int active = int(Bay::Patch);
  bool preset_enabled = false;
};

struct BaySwitcherResult {
  bool changed = false;
  bool blocked = false;
  Rect preset_rect{};
};

float bay_switcher_height(const Theme& theme);
float bay_switcher_width(const Theme& theme, const FontSet& fonts);
BaySwitcherResult draw_bay_switcher(const char* id, const Rect& rect, BaySwitcherState& state, const Theme& theme,
                                    const FontSet& fonts);

}
