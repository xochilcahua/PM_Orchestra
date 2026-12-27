// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <tad/theme.h>

#include <imgui.h>
#include <pmo/gui/ui.h>

#include <utility>
#include <vector>

namespace pmo::ui::fill {

class KeptColors {
 public:
  KeptColors(ImDrawList* dl, std::vector<std::pair<int, int>>* ranges);
  ~KeptColors();
  KeptColors(const KeptColors&) = delete;
  KeptColors& operator=(const KeptColors&) = delete;

 private:
  KeptColors* prev_ = nullptr;
  ImDrawList* dl_ = nullptr;
  std::vector<std::pair<int, int>>* ranges_ = nullptr;
  friend class KeepColor;
};

class KeepColor {
 public:
  explicit KeepColor(ImDrawList* dl);
  ~KeepColor();
  KeepColor(const KeepColor&) = delete;
  KeepColor& operator=(const KeepColor&) = delete;

 private:
  ImDrawList* dl_ = nullptr;
  int begin_ = 0;
};

void snap_span(float& lo, float& hi, float density);
float line_width(float width);
float shift(float distance);
gui::Rect snapped(const gui::Rect& r);
void rect(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 c);
void rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c);
void outline(ImDrawList* dl, const gui::Rect& r, ImU32 c, float t);
void outline(ImDrawList* dl, const gui::Rect& r, Color c, float t);
void line(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 c, float t, bool square_caps);
void push_input_frame(const char* id, const gui::Rect& r, Color resting, Color lit);
void item_outline(Color c, float t);
void ring(ImDrawList* dl, const gui::Rect& r, ImU32 c, float gap, float t);
void bottom_line(ImDrawList* dl, const gui::Rect& r, Color c, float t);

}
