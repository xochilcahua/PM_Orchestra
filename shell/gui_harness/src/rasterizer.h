// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>
#include <pmo/gui/ui.h>

namespace pmo::gui {

void raster_update_textures(ImDrawData* draw_data);

void raster_render(ImDrawData* draw_data, float scale, Rgba clear, Image& image);

}
