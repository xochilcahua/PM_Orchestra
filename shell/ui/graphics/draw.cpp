// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/graphic.h>
#include <tad/fill.h>

#include <algorithm>
#include <cmath>

namespace pmo::ui {

namespace {

constexpr float kPadX = 5.0f;
constexpr float kPadY = 6.0f;
constexpr float kCurveWidth = 1.7f;
constexpr float kFaintCurveWidth = 1.0f;
constexpr float kHandleRadius = 4.0f;
constexpr float kDash = 3.0f;
constexpr float kKnobRadius = 2.6f;
constexpr float kCaptionHeight = 9.0f;

Color faded(Color c, float alpha) {
  c.a = uint8_t(std::lround(float(c.a) * alpha));
  return c;
}

Color ink_of(const ColorTokens& col, GraphicInk ink) {
  switch (ink) {
    case GraphicInk::Accent: return col.accent;
    case GraphicInk::Ink: return col.ink;
    default: return col.ink_muted;
  }
}

ImVec2 place(const Rect& plot, ImVec2 p) {
  return {plot.x0 + std::clamp(p.x, 0.0f, 1.0f) * plot.w(), plot.y1 - std::clamp(p.y, 0.0f, 1.0f) * plot.h()};
}

void draw_fill(ImDrawList* dl, const Rect& plot, const GraphicLine& line, float to, ImU32 color) {
  const float base = place(plot, {0.0f, to}).y;
  const ImDrawListFlags flags = dl->Flags;
  dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
  for (size_t i = 1; i < line.points.size(); ++i) {
    const ImVec2 a = place(plot, line.points[i - 1]);
    const ImVec2 b = place(plot, line.points[i]);
    if (b.x - a.x < 0.01f) continue;
    if ((a.y - base) * (b.y - base) < 0.0f) {
      const float x = a.x + (b.x - a.x) * (base - a.y) / (b.y - a.y);
      dl->AddTriangleFilled(a, {x, base}, {a.x, base}, color);
      dl->AddTriangleFilled(b, {b.x, base}, {x, base}, color);
    } else {
      dl->AddQuadFilled(a, b, {b.x, base}, {a.x, base}, color);
    }
  }
  dl->Flags = flags;
}

void draw_dashes(ImDrawList* dl, const std::vector<ImVec2>& points, ImU32 color, float width, float dash) {
  float travelled = 0.0f;
  for (size_t i = 1; i < points.size(); ++i) {
    const ImVec2 a = points[i - 1], b = points[i];
    const float length = std::hypot(b.x - a.x, b.y - a.y);
    for (float t = 0.0f; t < length;) {
      const float phase = std::fmod(travelled, 2.0f * dash);
      const float step = std::min(length - t, (phase < dash ? dash : 2.0f * dash) - phase + 1e-3f);
      if (phase < dash)
        dl->AddLine({a.x + (b.x - a.x) * t / length, a.y + (b.y - a.y) * t / length},
                    {a.x + (b.x - a.x) * (t + step) / length, a.y + (b.y - a.y) * (t + step) / length}, color, width);
      t += step;
      travelled += step;
    }
  }
}

}

Rect graphic_plot_area(const Rect& frame, float scale) {
  return {frame.x0 + kPadX * scale, frame.y0 + kPadY * scale, frame.x1 - kPadX * scale, frame.y1 - kPadY * scale};
}

void draw_module_graphic(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const Rect& frame, float scale,
                         const ModuleGraphic& graphic, GraphicDetail detail) {
  const ColorTokens& col = theme.colors().color;
  Rect plot = graphic_plot_area(frame, scale);
  if (detail == GraphicDetail::Full && !graphic.caption.empty()) plot.y0 += kCaptionHeight * scale;
  const float hairline = std::max(1.0f, scale);
  dl->PushClipRect({frame.x0 - 1.0f, frame.y0 - 1.0f}, {frame.x1 + 1.0f, frame.y1 + 1.0f}, true);
  if (detail != GraphicDetail::Outline) {
    fill::rect(dl, frame.x0, frame.y0, frame.x1, frame.y1, col.bg);
    fill::outline(dl, frame, col.border_subtle, scale);
    if (graphic.axis) {
      const float y = std::round(place(plot, {0.0f, *graphic.axis}).y);
      fill::rect(dl, plot.x0, y, plot.x1, y + hairline, col.border_subtle);
    }
  }
  if (detail == GraphicDetail::Full)
    for (float column : graphic.columns) {
      const float x = std::round(place(plot, {column, 0.0f}).x);
      fill::rect(dl, x, plot.y0, x + hairline, plot.y1, faded(col.border_subtle, 0.45f));
    }
  if (graphic.fill_to && detail != GraphicDetail::Outline)
    for (const GraphicLine& line : graphic.lines)
      if (line.ink == GraphicInk::Accent && !line.dashed)
        draw_fill(dl, plot, line, *graphic.fill_to, to_u32(faded(col.accent, 0.09f)));
  for (const GraphicBar& bar : graphic.bars) {
    const ImVec2 a = place(plot, {bar.x, bar.from});
    const ImVec2 b = place(plot, {bar.x, bar.to});
    const float half = std::max(0.5f, (bar.width > 0.0f ? bar.width * plot.w() : 2.0f * scale) * 0.5f);
    fill::rect(dl, a.x - half, std::min(a.y, b.y), a.x + half, std::max(a.y, b.y), ink_of(col, bar.ink));
    if (bar.knob && detail == GraphicDetail::Full)
      dl->AddCircleFilled(b, kKnobRadius * scale, to_u32(ink_of(col, bar.ink)), 16);
  }
  std::vector<ImVec2> screen;
  for (const GraphicLine& line : graphic.lines) {
    if (detail == GraphicDetail::Outline && line.ink == GraphicInk::Muted) continue;
    screen.clear();
    for (const ImVec2& p : line.points) screen.push_back(place(plot, p));
    if (screen.size() < 2) continue;
    const float width = std::max(1.0f, (line.ink == GraphicInk::Muted ? kFaintCurveWidth : kCurveWidth) * scale);
    if (line.dashed)
      draw_dashes(dl, screen, to_u32(ink_of(col, line.ink)), width, std::max(2.0f, kDash * scale));
    else
      dl->AddPolyline(screen.data(), int(screen.size()), to_u32(ink_of(col, line.ink)), ImDrawFlags_None, width);
  }
  if (detail == GraphicDetail::Full) {
    for (const GraphicHandle& handle : graphic.handles) {
      const ImVec2 at = place(plot, handle.at);
      dl->AddCircleFilled(at, kHandleRadius * scale, to_u32(col.panel), 20);
      dl->AddCircle(at, kHandleRadius * scale, to_u32(col.accent), 20, std::max(1.0f, 1.6f * scale));
    }
    if (!graphic.caption.empty())
      dl->AddText(fonts.mono, 9.0f * scale, {frame.x0 + 5.0f * scale, frame.y0 + 2.0f * scale},
                  to_u32(col.ink_muted), graphic.caption.c_str());
  }
  dl->PopClipRect();
}

}
