// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/theme.h>

namespace pmo::ui {

inline constexpr float kWheelLinePixels = 20.0f;

struct ScrollbarDrag {
  bool active = false;
  float grab = 0.0f;
};

float wheel_pixels();
bool draw_scrollbar(const char* id, const gui::Rect& track, float view_height, float content_height, float max_scroll,
                    float& scroll, ScrollbarDrag& drag, const Theme& theme);

}
