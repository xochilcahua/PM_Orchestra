// SPDX-License-Identifier: GPL-3.0-or-later
#include <graphics/level_meter.h>
#include <tad/fill.h>

#include <algorithm>
#include <cmath>

namespace pmo::ui {

namespace {
constexpr float kLabelWidth = 17.0f;
constexpr float kPadX = 7.0f;
constexpr float kPadY = 7.0f;
constexpr float kBarHeight = 10.0f;
constexpr float kLabelSize = 9.0f;
constexpr float kClipDb = 0.5f;
}

std::array<Rect, 2> level_meter_tracks(const Rect& frame, float scale) {
  const float x0 = frame.x0 + kLabelWidth * scale, x1 = frame.x1 - kPadX * scale, high = kBarHeight * scale;
  return {Rect{x0, frame.y0 + kPadY * scale, x1, frame.y0 + kPadY * scale + high},
          Rect{x0, frame.y1 - kPadY * scale - high, x1, frame.y1 - kPadY * scale}};
}

void draw_level_meter(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const Rect& frame, float scale,
                      const MeterLevels& levels, GraphicDetail detail) {
  const ColorTokens& col = theme.colors().color;
  const std::array<Rect, 2> tracks = level_meter_tracks(frame, scale);
  const float clip = std::pow(10.0f, kClipDb / 20.0f);
  const char* labels[] = {"L", "R"};
  for (size_t side = 0; side < tracks.size(); ++side) {
    const Rect& track = tracks[side];
    const float level = levels.peak[side];
    fill::rect(dl, track.x0, track.y0, track.x1, track.y1, col.border_subtle);
    const float filled = track.w() * meter_fraction(level);
    if (filled > 0.0f)
      fill::rect(dl, track.x0, track.y0, track.x0 + filled, track.y1, level > clip ? col.status_error : col.ink);
    if (detail == GraphicDetail::Full)
      dl->AddText(fonts.mono, kLabelSize * scale,
                  {frame.x0 + 5.0f * scale, track.y0 + 0.5f * (track.h() - kLabelSize * scale) - scale},
                  to_u32(col.ink_muted), labels[side]);
  }
}

}
