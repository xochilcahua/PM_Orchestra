// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <graphics/graphic.h>
#include <output_meter/output_meter.h>

#include <array>

namespace pmo::ui {

std::array<Rect, 2> level_meter_tracks(const Rect& frame, float scale);
void draw_level_meter(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const Rect& frame, float scale,
                      const MeterLevels& levels, GraphicDetail detail);

}
