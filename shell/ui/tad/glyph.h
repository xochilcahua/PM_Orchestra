// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

struct GlyphAccentPoint {
  float x = 0.0f;
  float y = 0.0f;
  float r = 0.0f;
};

struct Glyph {
  std::array<float, 4> view_box{0.0f, 0.0f, 240.0f, 240.0f};
  float stroke_width = 1.5f;
  std::vector<std::string> paths;
  std::vector<GlyphAccentPoint> accent_points;
};

const std::vector<std::string>& glyph_names();
const Glyph& glyph(std::string_view name);
const Glyph& default_glyph();

struct GlyphParseResult {
  bool ok = false;
  Glyph glyph;
  std::string warning;
  std::string error;
};

GlyphParseResult parse_svg_to_glyph(std::string_view svg);

void draw_glyph(ImDrawList* dl, const Glyph& g, float x0, float y0, float x1, float y1, ImU32 ink, ImU32 accent,
                float stroke_px = 0.0f);
bool draw_glyph(ImDrawList* dl, std::string_view name, float x0, float y0, float x1, float y1, ImU32 ink, ImU32 accent,
                float stroke_px = 0.0f);

}
